package com.example.wdghud

import com.example.wdghud.geometry.SectorId
import com.example.wdghud.geometry.WdgWarsGrid
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class MyLossesTest {
    private fun loss(aps: Long, status: MyLosses.Status = MyLosses.Status.SKIRMISH) =
        MyLosses.Loss(status, aps, 1, "OWNER", 0, null, null, null)

    @Test fun statusIsCaseInsensitiveAndRejectsOthers() {
        assertEquals(MyLosses.Status.LOST, MyLosses.status("lost"))
        assertEquals(MyLosses.Status.SKIRMISH, MyLosses.status("Skirmish"))
        assertNull(MyLosses.status("held"))
        assertNull(MyLosses.status(null))
    }

    @Test fun cellCornerWithFloatNoiseIsTheAppSector() {
        // Server cells use the south-west corner; 39.300000000000004 is 39.30.
        assertEquals(WdgWarsGrid.sectorAt(39.31, -76.43), MyLosses.sectorOf(39.300000000000004, -76.44))
        assertEquals(WdgWarsGrid.sectorAt(39.27, -76.59), MyLosses.sectorOf(39.26, -76.60000000000001))
        assertEquals(SectorId(1964, -3822), MyLosses.sectorOf(39.28, -76.44))
        assertNull(MyLosses.sectorOf(Double.NaN, -76.0))
    }

    @Test fun bboxCoversTheFiveByFive() {
        // Sector 39.28..39.30 x -76.44..-76.42 at the center.
        val center = SectorId(1964, -3822)
        assertEquals("39.24000,-76.48000,39.34000,-76.38000", MyLosses.bbox(center))
    }

    @Test fun colorConvertsToRgb565() {
        assertEquals(0x981F, MyLosses.color565("#9900ff"))
        assertEquals(0xFFFF, MyLosses.color565("#ffffff"))
        assertNull(MyLosses.color565(null))
        assertNull(MyLosses.color565("purple"))
    }

    @Test fun serverTimestampParsesToUtc() {
        assertEquals(1_796_645_738_802L, MyLosses.parseTime("2026-12-07 12:15:38.802148+00"))
        assertEquals(1_796_645_738_000L, MyLosses.parseTime("2026-12-07 12:15:38+00"))
        assertNull(MyLosses.parseTime("yesterday"))
        assertNull(MyLosses.parseTime(null))
    }

    @Test fun headlineAndAge() {
        val l = loss(61, MyLosses.Status.LOST).copy(lastLossEpochMs = 1_000_000L)
        assertEquals("LOST // -61 AP", MyLosses.headline(l))
        assertEquals("SKIRMISH // -4 AP", MyLosses.headline(loss(4)))
        assertEquals("2H AGO", MyLosses.ago(l, 1_000_000L + 2 * 3_600_000L + 5_000L))
        assertNull(MyLosses.ago(loss(4), 0L))
    }

    @Test fun repeatedSectorKeepsTheBiggerLoss() {
        val id = SectorId(1, 2)
        val out = MyLosses.index(listOf(id to loss(3), id to loss(9), id to loss(5)))
        assertEquals(9L, out[id]!!.apsLost)
    }

    @Test fun markerColorFollowsApLost() {
        assertEquals(MyLosses.SEVERE_565, MyLosses.marker565(500))
        assertEquals(MyLosses.SEVERE_565, MyLosses.marker565(2_000))
        assertEquals(MyLosses.HEAVY_565, MyLosses.marker565(499))
        assertEquals(MyLosses.HEAVY_565, MyLosses.marker565(100))
        assertEquals(MyLosses.MODERATE_565, MyLosses.marker565(99))
        assertEquals(MyLosses.MODERATE_565, MyLosses.marker565(50))
        assertEquals(MyLosses.LIGHT_565, MyLosses.marker565(49))
        assertEquals(MyLosses.LIGHT_565, MyLosses.marker565(25))
        assertNull(MyLosses.marker565(24))
        assertNull(MyLosses.marker565(0))
    }
}
