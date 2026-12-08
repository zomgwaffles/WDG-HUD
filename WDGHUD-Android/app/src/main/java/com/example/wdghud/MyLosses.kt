package com.example.wdghud

import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import android.util.Log
import android.webkit.CookieManager
import com.example.wdghud.geometry.SectorId
import com.example.wdghud.geometry.WdgWarsGrid
import org.json.JSONObject
import java.net.HttpURLConnection
import java.net.URL
import java.time.OffsetDateTime
import java.time.format.DateTimeFormatter
import java.time.format.DateTimeFormatterBuilder
import java.time.temporal.ChronoField
import java.util.Locale
import java.util.concurrent.Executors

/**
 * H8.25: the WDGWars "my losses" map layer (/api/my-losses?bbox=S,W,N,E).
 * Each cell is a 0.02° sector, keyed by its south-west corner, where the
 * player's gang recently lost AP: "lost" (another gang owns it now) or
 * "skirmish" (still ours, but being attacked). Phone HUD only for now.
 */
internal object MyLosses {
    enum class Status { LOST, SKIRMISH }

    /** One sector's losses, as the phone HUD shows them. */
    data class Loss(
        val status: Status,
        val apsLost: Long,
        val flips: Int,
        /** Gang holding the sector now. */
        val owner: String,
        val ownerAps: Long,
        /** Gang that took the most AP from us here; null when the server has none. */
        val attacker: String?,
        val attackerColor565: Int?,
        val lastLossEpochMs: Long?
    )

    /** Marker colors by AP lost (H8.28): 500+ red, 100+ orange, 50+ yellow, 25+ grey. */
    const val SEVERE_565 = 0xF800
    const val HEAVY_565 = 0xFD20
    const val MODERATE_565 = 0xFFE0
    const val LIGHT_565 = 0x8410

    fun status(raw: String?): Status? = when (raw?.lowercase(Locale.ROOT)) {
        "lost" -> Status.LOST
        "skirmish" -> Status.SKIRMISH
        else -> null
    }

    /**
     * Grid marker level for [apsLost]: 0 none (under 25 AP), 1 grey, 2 yellow,
     * 3 orange, 4 red. The HUD (LOSS packet) receives this level, not a color.
     */
    fun level(apsLost: Long): Int = when {
        apsLost >= 500 -> 4
        apsLost >= 100 -> 3
        apsLost >= 50 -> 2
        apsLost >= 25 -> 1
        else -> 0
    }

    /** Grid marker color for [apsLost]; null (no marker) under 25 AP. Sector Intel always shows the loss. */
    fun marker565(apsLost: Long): Int? = when (level(apsLost)) {
        4 -> SEVERE_565
        3 -> HEAVY_565
        2 -> MODERATE_565
        1 -> LIGHT_565
        else -> null
    }

    /** The cell's lat/lng is its south-west corner; float noise (39.300000000000004) snaps. */
    fun sectorOf(lat: Double, lng: Double): SectorId? =
        if (lat.isFinite() && lng.isFinite() && lat in -90.0..90.0 && lng in -180.0..180.0)
            WdgWarsGrid.sectorAt(lat, lng) else null

    /** "south,west,north,east" covering the 5x5 (radius 2) around [center]. */
    fun bbox(center: SectorId, radius: Int = 2): String {
        val sw = WdgWarsGrid.bounds(SectorId(center.north - radius, center.east - radius))
        val ne = WdgWarsGrid.bounds(SectorId(center.north + radius, center.east + radius))
        return String.format(Locale.ROOT, "%.5f,%.5f,%.5f,%.5f", sw.south, sw.west, ne.north, ne.east)
    }

    /** "#9900ff" -> RGB565, or null. */
    fun color565(hex: String?): Int? {
        if (hex == null || !Regex("^#[0-9A-Fa-f]{6}$").matches(hex)) return null
        val rgb = hex.substring(1).toInt(16)
        return (((rgb shr 19) and 31) shl 11) or (((rgb shr 10) and 63) shl 5) or ((rgb shr 3) and 31)
    }

    private val timestamp: DateTimeFormatter = DateTimeFormatterBuilder()
        .appendPattern("yyyy-MM-dd HH:mm:ss")
        .optionalStart().appendFraction(ChronoField.NANO_OF_SECOND, 0, 9, true).optionalEnd()
        .appendPattern("X")
        .toFormatter(Locale.ROOT)

    /** "2026-12-07 12:15:38.802148+00" -> epoch ms, or null. */
    fun parseTime(raw: String?): Long? = try {
        if (raw.isNullOrBlank()) null
        else OffsetDateTime.parse(raw.trim(), timestamp).toInstant().toEpochMilli()
    } catch (_: Exception) { null }

    /** "LOST 61 AP" / "SKIRMISH -41 AP". */
    fun headline(loss: Loss): String =
        if (loss.status == Status.LOST) "LOST // -${loss.apsLost} AP" else "SKIRMISH // -${loss.apsLost} AP"

    fun ago(loss: Loss, nowEpochMs: Long): String? =
        loss.lastLossEpochMs?.let { "${PhoneHudMirror.ageLabel(nowEpochMs - it).uppercase(Locale.ROOT)} AGO" }

    /** Cells keyed by sector; a repeated sector keeps the larger loss. */
    fun index(cells: List<Pair<SectorId, Loss>>): Map<SectorId, Loss> {
        val out = HashMap<SectorId, Loss>()
        for ((id, loss) in cells) {
            val old = out[id]
            if (old == null || loss.apsLost > old.apsLost) out[id] = loss
        }
        return out
    }
}

/**
 * Fetches /api/my-losses for the 5x5 around the GPS sector at most every
 * 5 minutes (sooner when the center moves). The server answers 401 to the
 * API key (RC27 field test), so it uses the WDGWars website login the app
 * already holds, like cell-detail; no login means no request. 10 minutes
 * back-off after a refusal. Results stay in memory only.
 */
internal object MyLossesRefresh {
    private const val TAG = "WDGHUD_LOSSES"
    private const val INTERVAL_MS = 5 * 60_000L
    private const val MIN_GAP_MS = 30_000L
    private const val REFUSED_BACKOFF_MS = 10 * 60_000L
    private var lastSkipLogMs = 0L
    private val executor = Executors.newSingleThreadExecutor()
    private val main = Handler(Looper.getMainLooper())

    private var inFlight = false
    private var lastAttemptMs = 0L
    private var lastSuccessMs = 0L
    private var lastCenter: SectorId? = null
    private var refusedUntilMs = 0L

    @Volatile var losses: Map<SectorId, MyLosses.Loss> = emptyMap()
        private set

    /** Hash of the key the current losses belong to; never the key itself. */
    private var keyHash = 0

    fun clear() { losses = emptyMap(); lastSuccessMs = 0L; lastCenter = null; refusedUntilMs = 0L }

    fun requestIfDue(key: String, center: SectorId, userAgent: String, onUpdated: () -> Unit) {
        val apiKey = key.trim()
        // Another account's losses must never show; start over on a key change.
        if (apiKey.hashCode() != keyHash) { clear(); keyHash = apiKey.hashCode(); onUpdated() }
        if (apiKey.isBlank() || inFlight || PortalHttpPolicy.isLimited()) return
        val now = SystemClock.elapsedRealtime()
        if (now < refusedUntilMs) return
        if (lastAttemptMs != 0L && now - lastAttemptMs < MIN_GAP_MS) return
        if (lastSuccessMs != 0L && center == lastCenter && now - lastSuccessMs < INTERVAL_MS) return
        val cookies = try { CookieManager.getInstance().getCookie("https://wdgwars.pl/") }
            catch (_: Exception) { null }
        if (cookies.isNullOrBlank()) {
            if (now - lastSkipLogMs > 10 * 60_000L || lastSkipLogMs == 0L) {
                lastSkipLogMs = now
                Log.i(TAG, "H8.25 SKIP no WDGWars website login in the app")
            }
            return
        }
        val agent = PortalHttpPolicy.webUserAgent(userAgent)
        inFlight = true
        lastAttemptMs = now
        val bbox = MyLosses.bbox(center)
        executor.execute {
            var result: Map<SectorId, MyLosses.Loss>? = null
            var refused = false
            var conn: HttpURLConnection? = null
            try {
                conn = URL("https://wdgwars.pl/api/my-losses?bbox=$bbox").openConnection() as HttpURLConnection
                conn.connectTimeout = 15_000
                conn.readTimeout = 30_000
                conn.instanceFollowRedirects = false // NEVER send cookies to a redirect
                conn.setRequestProperty("Cookie", cookies)
                conn.setRequestProperty("Accept", "application/json")
                conn.setRequestProperty("User-Agent", agent)
                conn.setRequestProperty("Referer", "https://wdgwars.pl/map?show=mylosses")
                val status = PortalHttpPolicy.responseCode(conn)
                val json = status == 200 && conn.contentType.orEmpty().contains("json", ignoreCase = true)
                if (!json) {
                    refused = status in 300..403
                    Log.w(TAG, "H8.25 my-losses HTTP $status type=${conn.contentType}")
                } else {
                    val body = JSONObject(conn.inputStream.bufferedReader().use { it.readText() })
                    if (!body.optBoolean("ok", false)) Log.w(TAG, "H8.25 my-losses ok=false")
                    else result = parse(body)
                }
            } catch (e: Exception) {
                Log.w(TAG, "H8.25 my-losses: ${e.javaClass.simpleName}: ${e.message}")
            } finally { conn?.disconnect() }
            main.post {
                inFlight = false
                if (apiKey.hashCode() != keyHash) return@post // key changed meanwhile
                if (refused) refusedUntilMs = SystemClock.elapsedRealtime() + REFUSED_BACKOFF_MS
                if (result != null) {
                    lastSuccessMs = SystemClock.elapsedRealtime()
                    lastCenter = center
                    losses = result
                    Log.i(TAG, "H8.25 my-losses center=$center cells=${result.size} " +
                        "lost=${result.values.count { it.status == MyLosses.Status.LOST }}")
                    onUpdated()
                }
            }
        }
    }

    private fun parse(body: JSONObject): Map<SectorId, MyLosses.Loss> {
        val cells = body.optJSONArray("cells") ?: return emptyMap()
        val rows = ArrayList<Pair<SectorId, MyLosses.Loss>>()
        for (i in 0 until minOf(cells.length(), 2000)) {
            val c = cells.optJSONObject(i) ?: continue
            val status = MyLosses.status(c.optString("status", "")) ?: continue
            val id = MyLosses.sectorOf(c.optDouble("lat", Double.NaN), c.optDouble("lng", Double.NaN)) ?: continue
            fun text(name: String): String? =
                if (c.isNull(name)) null else c.optString(name, "").trim().takeIf { it.isNotEmpty() }
            rows += id to MyLosses.Loss(
                status = status,
                apsLost = c.optLong("aps_lost", 0L).coerceAtLeast(0L),
                flips = c.optInt("flips", 0).coerceAtLeast(0),
                owner = TeamProfileWire.safeAscii(text("owner") ?: "UNKNOWN", 96),
                ownerAps = c.optLong("owner_aps", 0L).coerceAtLeast(0L),
                attacker = text("top_gang")?.let { TeamProfileWire.safeAscii(it, 96) },
                attackerColor565 = MyLosses.color565(text("top_color")),
                lastLossEpochMs = MyLosses.parseTime(text("last_loss"))
            )
        }
        return MyLosses.index(rows)
    }
}
