package com.example.wdghud

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.content.Context
import android.net.ConnectivityManager
import android.net.NetworkCapabilities
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import android.util.Log
import android.webkit.CookieManager
import android.webkit.WebSettings
import com.example.wdghud.geometry.SectorId
import com.example.wdghud.geometry.WdgWarsGrid
import org.json.JSONObject
import java.net.HttpURLConnection
import java.net.URL
import java.util.Locale
import java.util.concurrent.ConcurrentHashMap
import java.util.concurrent.Executors
import java.util.concurrent.Future
import kotlin.math.round

/**
 * Home Wi-Fi area pre-load (21 x 21 sectors around the GPS sector).
 *
 * Runs only on an unmetered, validated network (home Wi-Fi), one request at a
 * time, at most one request per second (WDGWars limit is 120/min), slowing
 * down further when the server is slow, waiting while the 5x5 prefetch or
 * lookahead is fetching (PortalBusy), and stops
 * at once on HTTP 429, on a metered network, or when the website login is
 * missing/expired. Each validated sector is written straight into the
 * cumulative SQLite history (SectorCacheStore), which the Activity and the
 * driving service already read whenever GPS enters a new sector. Nothing is
 * ever deleted, and an older result can never replace a newer row.
 *
 * Called on the main thread from whichever component currently owns GPS.
 */
internal object AreaPreloader {
    private const val TAG = "WDGHUD_PRELOAD"
    private const val CHANNEL = "wdghud_preload"
    private const val NOTIF_ID = 0x5D1

    private val executor = Executors.newSingleThreadExecutor()
    private val main = Handler(Looper.getMainLooper())
    @Volatile private var generation = 0
    private var job: Future<*>? = null
    private var running = false
    private var passCenter: SectorId? = null
    private var lastPassEndMs: Long? = null
    private var lastSkipLogMs = 0L
    /** elapsedRealtime until which a no-record (e.g. water) sector is skipped. */
    private val noRecordUntil = ConcurrentHashMap<SectorId, Long>()
    /** Timeouts in a row per sector; an answer clears it. */
    private val timeoutsInARow = ConcurrentHashMap<SectorId, Int>()

    private fun now() = SystemClock.elapsedRealtime()

    /** Cache key shared with MainActivity.detailCacheKey and the service key(). */
    private fun cacheKey(id: SectorId): String {
        val (lat, lon) = WdgWarsGrid.queryPoint(id)
        return "${round(lat * 1000000.0).toLong()}:${round(lon * 1000000.0).toLong()}"
    }

    fun onUnmeteredNetwork(context: Context): Boolean = try {
        val cm = context.getSystemService(ConnectivityManager::class.java)
        val caps = cm?.getNetworkCapabilities(cm.activeNetwork)
        caps != null &&
            caps.hasCapability(NetworkCapabilities.NET_CAPABILITY_INTERNET) &&
            caps.hasCapability(NetworkCapabilities.NET_CAPABILITY_VALIDATED) &&
            caps.hasCapability(NetworkCapabilities.NET_CAPABILITY_NOT_METERED)
    } catch (_: Exception) { false }

    /** Main thread. Cheap when nothing is due; call on every GPS tick. */
    fun onCenter(context: Context, center: SectorId?) {
        if (center == null) return
        val clock = now()
        if (!AreaPreloadPlan.shouldStartPass(passCenter, lastPassEndMs, running, center, clock)) return
        val app = context.applicationContext
        if (!onUnmeteredNetwork(app) || PortalHttpPolicy.isLimited()) {
            if (running) stop("left Wi-Fi or rate limited")
            return
        }
        val cookies = try { CookieManager.getInstance().getCookie("https://wdgwars.pl/") }
            catch (_: Exception) { null }
        if (cookies.isNullOrBlank()) {
            if (clock - lastSkipLogMs > 60_000L) {
                lastSkipLogMs = clock
                Log.i(TAG, "SKIP no WDGWars website login; sign in from the app to pre-load")
            }
            return
        }
        val agent = try { WebSettings.getDefaultUserAgent(app) } catch (_: Exception) { "Mozilla/5.0" }
        if (running) stop("moved to a new area")
        passCenter = center
        running = true
        val gen = ++generation
        Log.i(TAG, "START center=$center radius=${AreaPreloadPlan.RADIUS}")
        job = executor.submit { runPass(app, center, gen, cookies, agent) }
    }

    /** Main thread. Keeps every row already saved. */
    fun stop(reason: String) {
        generation++
        job?.cancel(true)
        job = null
        if (running) {
            running = false
            lastPassEndMs = now()
            Log.i(TAG, "STOP reason=$reason")
        }
    }

    private fun runPass(app: Context, center: SectorId, gen: Int, cookies: String, agent: String) {
        var ok = 0
        var noRecord = 0
        var timedOut = 0
        var failed = 0
        var stopReason = "done"
        var total = 0
        try {
            val area = AreaPreloadPlan.area(center)
            val keys = area.associateBy(::cacheKey)
            val stored = SectorCacheStore.loadKeys(app, keys.keys)
            val maxAge = AreaPreloadPlan.refreshAgeMs(StaleIntervalSettings.ttlMs(app))
            val start = now()
            val targets = AreaPreloadPlan.targets(center,
                isFresh = { id ->
                    val entry = stored[cacheKey(id)]
                    entry != null && entry.fetchedAtMs <= start && start - entry.fetchedAtMs < maxAge &&
                        validDetail(entry.payload)
                },
                canRequest = { id ->
                    (noRecordUntil[id] ?: 0L) <= start && SectorUnavailableBackoff.canRetry(id)
                })
            total = targets.size
            Log.i(TAG, "PLAN center=$center area=${area.size} stored=${stored.size} " +
                "toFetch=$total maxAgeMin=${maxAge / 60_000L} (inner 5x5 left to lookahead)")
            if (total == 0) return
            notify(app, "Pre-loading area · 0/$total", 0, total)
            var lastStart: Long? = null
            var pause = 0L
            var errorStreak = 0
            var noAnswerStreak = 0
            var yieldLogged = false
            for ((index, id) in targets.withIndex()) {
                if (gen != generation || Thread.currentThread().isInterrupted) { stopReason = "cancelled"; break }
                if (pause > 0L) Thread.sleep(pause)
                // The visible 5x5 always goes first: never keep a second
                // portal request open while the Activity or service fetches.
                while (PortalBusy.any && gen == generation) {
                    if (!yieldLogged) { Log.i(TAG, "YIELD to 5x5 prefetch"); yieldLogged = true }
                    Thread.sleep(500L)
                }
                yieldLogged = false
                if (gen != generation) { stopReason = "cancelled"; break }
                if (!onUnmeteredNetwork(app)) { stopReason = "left Wi-Fi"; break }
                if (PortalHttpPolicy.isLimited()) { stopReason = "rate limited"; break }
                val wait = AreaPreloadPlan.waitBeforeNextMs(lastStart, now())
                if (wait > 0L) Thread.sleep(wait)
                lastStart = now()
                val result = fetch(id, cookies, agent)
                val durationMs = now() - lastStart
                pause = AreaPreloadPlan.pauseAfterMs(durationMs, when (result) {
                    is Result.Failed -> AreaPreloadPlan.Outcome.FAILED
                    Result.TimedOut -> AreaPreloadPlan.Outcome.TIMED_OUT
                    else -> AreaPreloadPlan.Outcome.ANSWERED
                })
                when (result) {
                    is Result.Ok -> {
                        if (gen != generation) { stopReason = "cancelled"; break }
                        SectorCacheStore.saveOne(app, cacheKey(id),
                            SectorCacheStore.Entry(result.payload, result.atMs))
                        timeoutsInARow.remove(id)
                        ok++
                        errorStreak = 0
                        noAnswerStreak = 0
                        Log.i(TAG, "OK id=$id ms=$durationMs")
                    }
                    Result.NoRecord -> {
                        timeoutsInARow.remove(id)
                        noRecordUntil[id] = now() + AreaPreloadPlan.NO_RECORD_COOLDOWN_MS
                        noRecord++
                        errorStreak = 0
                        noAnswerStreak = 0
                        Log.i(TAG, "NO_RECORD id=$id ms=$durationMs")
                    }
                    Result.TimedOut -> {
                        // First timeout: maybe just slow, retry on a later pass.
                        // Timed out again: probably empty (water), skip longer.
                        val count = (timeoutsInARow[id] ?: 0) + 1
                        timeoutsInARow[id] = count
                        val skipMs = AreaPreloadPlan.timeoutCooldownMs(count)
                        noRecordUntil[id] = now() + skipMs
                        timedOut++
                        noAnswerStreak++
                        val verdict = if (AreaPreloadPlan.probablyEmpty(count)) "probably empty" else "slow, retry later"
                        Log.i(TAG, "NO_ANSWER id=$id ms=$durationMs times=$count; $verdict, " +
                            "skipped ${skipMs / 60_000L} min")
                    }
                    Result.LoginExpired -> { stopReason = "website login expired"; break }
                    Result.RateLimited -> { stopReason = "rate limited (HTTP 429)"; break }
                    is Result.Failed -> {
                        failed++
                        errorStreak++
                        noAnswerStreak++
                        Log.w(TAG, "FAIL id=$id reason=${result.reason}")
                    }
                }
                if (AreaPreloadPlan.shouldGiveUp(errorStreak, noAnswerStreak)) {
                    stopReason = "WDGWars not answering"; break
                }
                val doneCount = index + 1
                if (doneCount % 10 == 0 || doneCount == total)
                    notify(app, "Pre-loading area · $doneCount/$total", doneCount, total)
            }
        } catch (_: InterruptedException) {
            stopReason = "cancelled"
        } catch (e: Exception) {
            stopReason = "error ${e.javaClass.simpleName}"
        } finally {
            Log.i(TAG, "END center=$center reason=$stopReason saved=$ok noRecord=$noRecord " +
                "noAnswer=$timedOut failed=$failed planned=$total")
            if (total > 0) {
                if (stopReason == "done") notify(app, "Area ready · $ok sectors saved", null, null)
                else notify(app, "Area pre-load paused ($stopReason) · $ok saved", null, null)
            }
            main.post {
                if (gen == generation) {
                    running = false
                    lastPassEndMs = now()
                    job = null
                }
            }
        }
    }

    private sealed class Result {
        class Ok(val payload: String, val atMs: Long) : Result()
        object NoRecord : Result()
        object TimedOut : Result()
        object LoginExpired : Result()
        object RateLimited : Result()
        class Failed(val reason: String) : Result()
    }

    private fun fetch(id: SectorId, cookies: String, agent: String): Result {
        val (lat, lon) = WdgWarsGrid.queryPoint(id)
        var connection: HttpURLConnection? = null
        return try {
            connection = URL("https://wdgwars.pl/api/cell-detail?lat=$lat&lng=$lon")
                .openConnection() as HttpURLConnection
            connection.instanceFollowRedirects = false // NEVER send cookies to a redirect
            connection.connectTimeout = 8_000
            connection.readTimeout = AreaPreloadPlan.READ_TIMEOUT_MS.toInt()
            connection.requestMethod = "GET"
            connection.setRequestProperty("Cookie", cookies)
            connection.setRequestProperty("Accept", "application/json")
            connection.setRequestProperty("User-Agent", PortalHttpPolicy.webUserAgent(agent))
            connection.setRequestProperty("Referer", "https://wdgwars.pl/")
            val status = PortalHttpPolicy.responseCode(connection)
            when {
                status == 404 || status == 204 -> Result.NoRecord
                status in 300..399 || status == 401 || status == 403 -> Result.LoginExpired
                status != 200 -> Result.Failed("HTTP $status")
                !(connection.contentType ?: "").lowercase(Locale.US).contains("json") -> Result.LoginExpired
                else -> {
                    val payload = connection.inputStream.bufferedReader().use { it.readText() }
                    // A response without a valid record stays UNKNOWN, never zero.
                    if (validDetail(payload)) Result.Ok(payload, now()) else Result.NoRecord
                }
            }
        } catch (e: java.net.SocketTimeoutException) {
            // Connecting is a network problem; a READ timeout means WDGWars
            // accepted the request but never answered (probably empty sector).
            if (e.message?.contains("connect", ignoreCase = true) == true)
                Result.Failed("connect timeout")
            else Result.TimedOut
        } catch (_: PortalRateLimitedException) {
            Result.RateLimited
        } catch (e: InterruptedException) {
            throw e
        } catch (e: Exception) {
            Result.Failed("${e.javaClass.simpleName}: ${e.message}")
        } finally {
            connection?.disconnect()
        }
    }

    /** Same acceptance rules as the driving service's validateDetail(). */
    private fun validDetail(text: String): Boolean = try {
        val obj = JSONObject(text)
        val total = obj.optLong("total", -1)
        val levels = obj.optJSONArray("levels")
        if (levels == null || !obj.optBoolean("ok", true) || total !in 0..Int.MAX_VALUE.toLong()) false
        else {
            var sum = 0L
            var valid = true
            val seen = mutableSetOf<Int>()
            for (i in 0 until levels.length()) {
                val level = levels.optJSONObject(i)
                val n = level?.optInt("lvl", 0) ?: 0
                val c = level?.optLong("c", -1) ?: -1
                if (n !in 1..255 || c !in 0..Int.MAX_VALUE.toLong() || !seen.add(n)) { valid = false; break }
                sum += c
            }
            valid && sum == total
        }
    } catch (_: Exception) { false }

    private fun notify(app: Context, text: String, progress: Int?, max: Int?) {
        try {
            val manager = app.getSystemService(NotificationManager::class.java) ?: return
            if (Build.VERSION.SDK_INT >= 26 && manager.getNotificationChannel(CHANNEL) == null)
                manager.createNotificationChannel(NotificationChannel(
                    CHANNEL, "Area pre-load", NotificationManager.IMPORTANCE_LOW))
            val builder = if (Build.VERSION.SDK_INT >= 26) Notification.Builder(app, CHANNEL)
                else Notification.Builder(app)
            builder.setSmallIcon(android.R.drawable.stat_sys_download)
                .setContentTitle("WDG // HUD")
                .setContentText(text)
                .setOnlyAlertOnce(true)
                .setOngoing(progress != null)
            if (progress != null && max != null && max > 0) builder.setProgress(max, progress, false)
            manager.notify(NOTIF_ID, builder.build())
        } catch (_: Exception) { /* Notifications are informational only. */ }
    }
}
