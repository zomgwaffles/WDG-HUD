package com.example.wdghud

import com.example.wdghud.geometry.SectorId
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class AreaPreloadPlanTest {
    private val center = SectorId(1964, -3826)

    @Test fun areaIs21By21AndNearestFirst() {
        val area = AreaPreloadPlan.area(center)
        assertEquals(441, area.size)
        assertEquals(441, area.toSet().size)
        assertEquals(center, area.first())
        val rings = area.map { AreaPreloadPlan.ring(center, it) }
        assertEquals(rings.sorted(), rings)
        assertEquals(10L, rings.last())
    }

    @Test fun targetsSkipInner5x5OwnedByLookahead() {
        val targets = AreaPreloadPlan.targets(center, isFresh = { false }, canRequest = { true })
        assertEquals(441 - 25, targets.size)
        assertTrue(targets.all { AreaPreloadPlan.ring(center, it) >= 3 })
        assertEquals(3L, AreaPreloadPlan.ring(center, targets.first()))
    }

    @Test fun freshAndCoolingDownSectorsAreNotRequested() {
        val fresh = SectorId(center.north + 3, center.east)
        val water = SectorId(center.north - 7, center.east + 2)
        val targets = AreaPreloadPlan.targets(center,
            isFresh = { it == fresh }, canRequest = { it != water })
        assertFalse(fresh in targets)
        assertFalse(water in targets)
        assertEquals(441 - 25 - 2, targets.size)
    }

    @Test fun fullyFreshAreaNeedsNoRequests() {
        assertTrue(AreaPreloadPlan.targets(center, { true }, { true }).isEmpty())
    }

    @Test fun pacingKeepsAtLeastOneSecondBetweenRequests() {
        assertEquals(0L, AreaPreloadPlan.waitBeforeNextMs(null, 5_000L))
        assertEquals(700L, AreaPreloadPlan.waitBeforeNextMs(5_000L, 5_300L))
        assertEquals(0L, AreaPreloadPlan.waitBeforeNextMs(5_000L, 6_000L))
        assertEquals(0L, AreaPreloadPlan.waitBeforeNextMs(9_000L, 5_000L)) // clock reset
        // 60 requests per minute at most: half the 120/min portal limit.
        assertTrue(60_000L / AreaPreloadPlan.MIN_REQUEST_GAP_MS <= 60L)
    }

    @Test fun slowServerSlowsThePreload() {
        val answered = AreaPreloadPlan.Outcome.ANSWERED
        // Fast answer: still at least one second apart.
        assertEquals(1_000L, AreaPreloadPlan.pauseAfterMs(200L, answered))
        // Slow answer: wait as long as the server took.
        assertEquals(9_600L, AreaPreloadPlan.pauseAfterMs(9_600L, answered))
        // Never longer than the read timeout for an answer.
        assertEquals(AreaPreloadPlan.READ_TIMEOUT_MS, AreaPreloadPlan.pauseAfterMs(60_000L, answered))
        // Error answer: fixed cool-off.
        assertEquals(AreaPreloadPlan.PAUSE_AFTER_FAILURE_MS,
            AreaPreloadPlan.pauseAfterMs(3_000L, AreaPreloadPlan.Outcome.FAILED))
        // Timeout: it already waited the full timeout, so no extra pause.
        assertEquals(AreaPreloadPlan.MIN_REQUEST_GAP_MS,
            AreaPreloadPlan.pauseAfterMs(30_000L, AreaPreloadPlan.Outcome.TIMED_OUT))
        // RC9: real answers took up to ~16 s; leave plenty of room.
        assertTrue(AreaPreloadPlan.READ_TIMEOUT_MS in 25_000L..45_000L)
    }

    @Test fun onlyARepeatedTimeoutCountsAsProbablyEmpty() {
        // First timeout: maybe just slow, retry on a later pass.
        assertFalse(AreaPreloadPlan.probablyEmpty(1))
        assertEquals(30L * 60_000L, AreaPreloadPlan.timeoutCooldownMs(1))
        // The retry falls in a later pass, never the same one.
        assertTrue(AreaPreloadPlan.timeoutCooldownMs(1) > AreaPreloadPlan.PASS_COOLDOWN_MS)
        // Timed out again: probably empty (water), skip 6 h.
        assertTrue(AreaPreloadPlan.probablyEmpty(2))
        assertEquals(AreaPreloadPlan.NO_RECORD_COOLDOWN_MS, AreaPreloadPlan.timeoutCooldownMs(2))
        assertEquals(AreaPreloadPlan.NO_RECORD_COOLDOWN_MS, AreaPreloadPlan.timeoutCooldownMs(5))
    }

    @Test fun waterPatchDoesNotEndThePassButADeadServerDoes() {
        // 19 probable-empty sectors in a row: keep going.
        assertFalse(AreaPreloadPlan.shouldGiveUp(errorStreak = 0, noAnswerStreak = 19))
        // 20 requests with no answer at all: WDGWars is likely down.
        assertTrue(AreaPreloadPlan.shouldGiveUp(errorStreak = 0, noAnswerStreak = 20))
        // 8 error answers in a row still stop the pass.
        assertFalse(AreaPreloadPlan.shouldGiveUp(errorStreak = 7, noAnswerStreak = 7))
        assertTrue(AreaPreloadPlan.shouldGiveUp(errorStreak = 8, noAnswerStreak = 8))
    }

    @Test fun refreshAgeIsAtLeastThreeHours() {
        assertEquals(AreaPreloadPlan.MIN_REFRESH_AGE_MS, AreaPreloadPlan.refreshAgeMs(30L * 60_000L))
        assertEquals(240L * 60_000L, AreaPreloadPlan.refreshAgeMs(240L * 60_000L))
    }

    @Test fun passStartRules() {
        val near = SectorId(center.north + 2, center.east)
        val far = SectorId(center.north + 3, center.east)
        // First fix always starts a pass.
        assertTrue(AreaPreloadPlan.shouldStartPass(null, null, false, center, 0L))
        // A running pass keeps going unless the user moved 3+ sectors.
        assertFalse(AreaPreloadPlan.shouldStartPass(center, null, true, near, 0L))
        assertTrue(AreaPreloadPlan.shouldStartPass(center, null, true, far, 0L))
        // Same area: wait out the cooldown after a finished pass.
        val end = 1_000_000L
        assertFalse(AreaPreloadPlan.shouldStartPass(center, end, false, near, end + 60_000L))
        assertTrue(AreaPreloadPlan.shouldStartPass(center, end, false, near,
            end + AreaPreloadPlan.PASS_COOLDOWN_MS))
    }
}
