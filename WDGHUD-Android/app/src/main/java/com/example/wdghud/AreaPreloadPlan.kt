package com.example.wdghud

import com.example.wdghud.geometry.SectorId
import kotlin.math.abs
import kotlin.math.max

/**
 * Pure planning rules for the home Wi-Fi area pre-load. No HTTP, GPS,
 * Android, BLE or storage side effects.
 *
 * Pre-loads a (2 * RADIUS + 1)^2 square (21 x 21 = 441 sectors) around the
 * GPS sector so a later drive starts with AP history already on the phone.
 * The inner 5 x 5 (radius <= INNER_RADIUS) is left to the existing moving
 * lookahead, so the two never request the same sector.
 */
internal object AreaPreloadPlan {
    const val RADIUS = 10
    const val INNER_RADIUS = 2

    /** WDGWars rules: 120 req/min per key. Pre-load uses at most half of it. */
    const val MIN_REQUEST_GAP_MS = 1_000L

    /**
     * Wait for an answer. The slowest real answers seen took ~10 s. Field
     * logs (RC7/RC8) showed the SAME sectors never answering on every pass:
     * WDGWars stalls on some empty/water sectors instead of saying "no data".
     */
    const val READ_TIMEOUT_MS = 15_000L

    /** Cool-off after an error answer (HTTP or network error, not a timeout). */
    const val PAUSE_AFTER_FAILURE_MS = 15_000L

    /** Give up on this pass after this many error answers in a row. */
    const val MAX_CONSECUTIVE_FAILURES = 8

    /**
     * Give up after this many requests in a row got no answer at all
     * (timeouts or errors). High enough that a patch of water sectors
     * cannot end a pass; low enough to stop if WDGWars is really down.
     */
    const val MAX_CONSECUTIVE_NO_ANSWER = 20

    enum class Outcome { ANSWERED, TIMED_OUT, FAILED }

    /** A pre-loaded row younger than this is not requested again. */
    const val MIN_REFRESH_AGE_MS = 3L * 60L * 60L * 1000L

    /** Minimum gap between two full planning passes for the same area. */
    const val PASS_COOLDOWN_MS = 10L * 60L * 1000L

    /** A sector without a record, or that never answers (e.g. water), is not re-requested for this long. */
    const val NO_RECORD_COOLDOWN_MS = 6L * 60L * 60L * 1000L

    /** Restart a running pass if the GPS center moved this many sectors. */
    const val RECENTER_DISTANCE = 3L

    /** Rows are refreshed when older than the longer of the user's AP setting and 3 h. */
    fun refreshAgeMs(userTtlMs: Long): Long = max(userTtlMs, MIN_REFRESH_AGE_MS)

    fun ring(center: SectorId, id: SectorId): Long =
        max(abs(id.north - center.north), abs(id.east - center.east))

    /** Every sector of the square, nearest ring first, then nearest by steps. */
    fun area(center: SectorId, radius: Int = RADIUS): List<SectorId> {
        require(radius in 0..50)
        val out = ArrayList<SectorId>((2 * radius + 1) * (2 * radius + 1))
        for (dn in -radius..radius) for (de in -radius..radius)
            out += SectorId(center.north + dn, center.east + de)
        return out.sortedWith(
            compareBy<SectorId> { ring(center, it) }
                .thenBy { abs(it.north - center.north) + abs(it.east - center.east) }
                .thenByDescending { it.north }
                .thenBy { it.east }
        )
    }

    /**
     * Sectors to request, in order: outside the inner 5 x 5, not fresh enough,
     * and not cooling down after a no-record answer.
     */
    fun targets(
        center: SectorId,
        isFresh: (SectorId) -> Boolean,
        canRequest: (SectorId) -> Boolean,
        radius: Int = RADIUS
    ): List<SectorId> = area(center, radius).filter { id ->
        ring(center, id) > INNER_RADIUS && !isFresh(id) && canRequest(id)
    }

    /** Milliseconds to wait before the next request may start. */
    fun waitBeforeNextMs(lastStartMs: Long?, nowMs: Long): Long {
        if (lastStartMs == null || nowMs < lastStartMs) return 0L
        return (MIN_REQUEST_GAP_MS - (nowMs - lastStartMs)).coerceAtLeast(0L)
    }

    /**
     * Pause after a request finished, before the next may start. When the
     * server is slow, slow down with it: wait at least as long as it took.
     */
    fun pauseAfterMs(durationMs: Long, outcome: Outcome): Long = when (outcome) {
        Outcome.FAILED -> PAUSE_AFTER_FAILURE_MS
        // A probable empty sector: it already used the full timeout.
        Outcome.TIMED_OUT -> MIN_REQUEST_GAP_MS
        Outcome.ANSWERED -> durationMs.coerceIn(0L, READ_TIMEOUT_MS).coerceAtLeast(MIN_REQUEST_GAP_MS)
    }

    /** True when a pass should stop because WDGWars is not answering. */
    fun shouldGiveUp(errorStreak: Int, noAnswerStreak: Int): Boolean =
        errorStreak >= MAX_CONSECUTIVE_FAILURES || noAnswerStreak >= MAX_CONSECUTIVE_NO_ANSWER

    /** True when a new pass should replace or follow the previous one. */
    fun shouldStartPass(
        previousCenter: SectorId?,
        previousPassEndMs: Long?,
        running: Boolean,
        center: SectorId,
        nowMs: Long
    ): Boolean {
        val moved = previousCenter == null || ring(previousCenter, center) >= RECENTER_DISTANCE
        if (running) return moved
        if (moved) return true
        return previousPassEndMs == null || nowMs - previousPassEndMs >= PASS_COOLDOWN_MS
    }
}
