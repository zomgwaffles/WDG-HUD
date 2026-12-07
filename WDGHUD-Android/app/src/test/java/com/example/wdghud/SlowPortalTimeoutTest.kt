package com.example.wdghud

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

/** Every WDGWars data fetch must outwait the ~10-16 s answers seen in the field. */
class SlowPortalTimeoutTest {
    @Test fun allSectorFetchersShareTheSlowServerBudget() {
        assertTrue(PortalHttpPolicy.SLOW_READ_TIMEOUT_MS in 25_000..45_000)
        val budget = PortalHttpPolicy.SLOW_READ_TIMEOUT_MS.toLong()
        assertEquals(budget, SectorFiveByFivePrefetch.FIRST_JS_TIMEOUT_MS)
        assertEquals(budget, SectorFiveByFivePrefetch.RETRY_JS_TIMEOUT_MS)
        assertEquals(budget, AreaPreloadPlan.READ_TIMEOUT_MS)
    }
}
