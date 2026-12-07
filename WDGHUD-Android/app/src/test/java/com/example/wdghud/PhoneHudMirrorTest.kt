package com.example.wdghud

import com.example.wdghud.PhoneHudMirror as M
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/** The phone HUD must pick exactly what the watch firmware shows. */
class PhoneHudMirrorTest {
    @Test fun tiersFollowWatchBands() {
        val c = M.tierCounts(mapOf(1 to 2L, 10 to 3L, 11 to 4L, 100 to 1L, 101 to 6L, 255 to 1L))
        assertEquals(5L, c[1])   // L1-L10
        assertEquals(4L, c[2])   // L11
        assertEquals(8L, c[10])  // L100, and L101+ fold into T10 as on the watch
    }

    @Test fun topThreeMostApsFirst() {
        val c = LongArray(11).also { it[2] = 5; it[4] = 9; it[7] = 1; it[9] = 7 }
        assertEquals(listOf(4 to 9L, 9 to 7L, 2 to 5L), M.topTiers(c))
    }

    @Test fun tiesKeepTheLowerTierFirstLikeTheWatch() {
        // assignVisible() uses strict '>' while scanning tiers upward.
        val c = LongArray(11).also { it[3] = 4; it[5] = 4; it[8] = 4; it[9] = 4 }
        assertEquals(listOf(3 to 4L, 5 to 4L, 8 to 4L), M.topTiers(c))
    }

    @Test fun fewerThanThreeTiers() {
        val c = LongArray(11).also { it[6] = 2 }
        assertEquals(listOf(6 to 2L), M.topTiers(c))
        assertEquals(6, M.hardestTier(c))
        assertEquals(0, M.hardestTier(LongArray(11)))
    }

    @Test fun missingDataIsTheWatchUnknownTile() {
        val t = M.tile(null, null, 0x1234, fetching = true)
        assertFalse(t.available)
        assertTrue(t.fetching)
        val zero = M.tile(emptyMap(), 0L, M.GREY, false)
        assertTrue(zero.available)   // a valid zero-AP record prints 0, not ?
        assertEquals(0L, zero.total)
        assertTrue(zero.topTiers.isEmpty())
    }

    @Test fun textSizesMatchTheWatch() {
        assertEquals(2, M.totalTextSize(99_999))
        assertEquals(1, M.totalTextSize(100_000))
        assertEquals(2, M.tierTextSize("T10:99999"))   // 9 chars
        assertEquals(1, M.tierTextSize("T10:100000"))  // 10 chars
    }

    @Test fun headingOnlyMovesAtFiveMph() {
        assertEquals(0, M.nextHeading(0, 90f, 4.9))      // too slow: hold
        assertEquals(2, M.nextHeading(0, 90f, 5.0))      // E
        assertEquals(2, M.nextHeading(2, null, 30.0))    // no bearing: hold
        assertEquals(0, M.nextHeading(3, 359f, 20.0))    // wraps to N
        assertEquals(7, M.nextHeading(0, 315f, 20.0))    // NW
        assertEquals(1, M.nextHeading(0, 22.5f, 20.0))   // boundary goes to NE
    }

    @Test fun colorsAndArrowData() {
        assertEquals(0xFFFFFFFF.toInt(), M.argb(M.WHITE))
        assertEquals(0xFF000000.toInt(), M.argb(M.BG))
        assertEquals(0xFF00FFFF.toInt(), M.argb(M.CYAN_AP))
        assertEquals(M.WHITE, M.tierColor565(10))
        assertEquals(8, M.ARROW.size)
        assertTrue(M.ARROW.all { it.size == 22 && it.all { row -> row in 0 until (1 shl 22) } })
    }

    @Test fun frameColorMatchesWhatTheWatchIsSent() {
        assertEquals(0x8410, WatchGeoPackets.frameColor565(null, null))
        assertEquals(0x8410, WatchGeoPackets.frameColor565("UNCLAIMED", "#FF0000"))
        assertEquals(0x8410, WatchGeoPackets.frameColor565("Gang", "red"))      // invalid color
        assertEquals(0xF800, WatchGeoPackets.frameColor565("Gang", "#FF0000"))
        assertEquals(0x07E0, WatchGeoPackets.frameColor565("Gang", "#00FF00"))
    }

    @Test fun ageLabels() {
        assertEquals("45s", M.ageLabel(45_000L))
        assertEquals("12m", M.ageLabel(12L * 60_000L))
        assertEquals("3h", M.ageLabel(3L * 3_600_000L))
        assertEquals("0s", M.ageLabel(-5L))
    }
}
