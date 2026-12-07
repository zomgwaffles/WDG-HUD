package com.example.wdghud

import com.example.wdghud.PhoneHudMirror as M
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/** 5x5 and SECTOR INTEL on the phone pick what Display.cpp draws. */
class PhoneHudIntelTest {
    @Test fun fiveByFiveShowsOneTierLowerWinsTies() {
        val c = LongArray(11).also { it[3] = 4; it[6] = 4; it[2] = 1 }
        assertEquals(3, M.dominantTier(c))
        c[8] = 9
        assertEquals(8, M.dominantTier(c))
        assertEquals(0, M.dominantTier(LongArray(11)))  // drawn as EMPTY
    }

    @Test fun fiveByFiveTotalShrinksPastFiveDigits() {
        assertEquals(2, M.fiveTotalSize(99_999))
        assertEquals(1, M.fiveTotalSize(100_000))
    }

    @Test fun fiveByFiveSlotsAreNorthUp() {
        assertEquals(2 to -2, M.fiveOffset(0))   // NW corner
        assertEquals(0 to 0, M.fiveOffset(12))   // GPS sector
        assertEquals(-2 to 2, M.fiveOffset(24))  // SE corner
    }

    @Test fun intelMaxLevelAndRows() {
        val levels = mapOf(3 to 2L, 15 to 1L, 120 to 4L, 50 to 0L)
        assertEquals(120, M.maxLevel(levels))
        assertEquals(10, M.maxTier(120))
        assertEquals("MAX LEVEL: L120", M.maxLevelLabel(120))
        assertEquals("MAX LEVEL: L00", M.maxLevelLabel(0))
        val rows = M.intelRows(levels)
        assertEquals(listOf("T1 L01-L10", "T2 L11-L20", "T10 L91+"), rows.map { it.label })
        assertEquals(listOf(2L, 1L, 4L), rows.map { it.count })
        assertEquals("T10 L91-L100", M.intelRows(mapOf(95 to 1L)).single().label)
    }

    @Test fun intelRowSpacing() {
        assertEquals(26, M.intelStride(1))
        assertEquals(26, M.intelStride(8))
        assertEquals(23, M.intelStride(10))
    }

    @Test fun gangNameWrapsLikeTheWatch() {
        assertEquals(M.GangLines(2, "SHORT GANG", null), M.gangLines("SHORT GANG"))
        val two = M.gangLines("THE NIGHT CRAWLERS OF EAST")
        assertEquals(2, two.size)
        assertEquals("THE NIGHT", two.line1)
        assertEquals("CRAWLERS OF EAST", two.line2)  // most even split, as Display.cpp
        val long = M.gangLines("X".repeat(40))
        assertEquals(1, long.size)
        assertNull(long.line2)
        assertTrue(M.knownGang("SHORT GANG"))
        assertFalse(M.knownGang("UNCLAIMED"))
        assertFalse(M.knownGang("UNKNOWN"))
    }

    @Test fun watchGangNameIsSanitized() {
        assertEquals("A?B", WatchGeoPackets.wireGangName("A,B", "#112233"))
        assertEquals("UNKNOWN", WatchGeoPackets.wireGangName("Crew", null))
    }
}
