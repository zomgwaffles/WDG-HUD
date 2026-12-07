package com.example.wdghud

import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/** Phone HUD keeps fetching its 5x5 with the watch disconnected. */
class PhoneOnlyRecheckTest {
    @Test fun watchOffAppOpenRechecks() =
        assertTrue(SectorFiveByFivePrefetch.phoneOnlyRecheck(appVisible = true, watchReady = false, validFix = true))

    @Test fun watchLinkedLeavesItToWatchEvents() =
        assertFalse(SectorFiveByFivePrefetch.phoneOnlyRecheck(appVisible = true, watchReady = true, validFix = true))

    @Test fun hiddenAppOrNoFixDoesNothing() {
        assertFalse(SectorFiveByFivePrefetch.phoneOnlyRecheck(appVisible = false, watchReady = false, validFix = true))
        assertFalse(SectorFiveByFivePrefetch.phoneOnlyRecheck(appVisible = true, watchReady = false, validFix = false))
    }
}
