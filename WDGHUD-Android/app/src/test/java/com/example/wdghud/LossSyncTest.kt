package com.example.wdghud

import com.example.wdghud.geometry.SectorId

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class LossSyncTest {
    private fun loss(aps: Long) = MyLosses.Loss(MyLosses.Status.LOST, aps, 1, "OWNER", 0, null, null, null)
    private val center = SectorId(1963, -3825)

    @Test fun levelsMatchTheMarkerThresholds() {
        assertEquals(4, MyLosses.level(500)); assertEquals(3, MyLosses.level(499))
        assertEquals(3, MyLosses.level(100)); assertEquals(2, MyLosses.level(99))
        assertEquals(2, MyLosses.level(50)); assertEquals(1, MyLosses.level(49))
        assertEquals(1, MyLosses.level(25)); assertEquals(0, MyLosses.level(24))
    }

    @Test fun packetIsNorthRowFirstWestToEast() {
        val losses = mapOf(
            SectorId(1965, -3827) to loss(600),  // north-west corner
            SectorId(1963, -3825) to loss(30),   // center
            SectorId(1961, -3823) to loss(60),   // south-east corner
            SectorId(1970, -3825) to loss(900),  // outside the window
        )
        val digits = "4" + "0".repeat(11) + "1" + "0".repeat(11) + "2"
        assertEquals("LOSS,1963,-3825,$digits", LossSync.packet(center, losses))
    }

    @Test fun sendsOnlyAfterSupportAndOnlyWhenChanged() {
        val sync = LossSync()
        val losses = mapOf(center to loss(120))
        assertNull(sync.next(center, losses))  // support not known yet
        assertTrue(sync.shouldProbe)
        sync.probeSent(0)
        assertTrue(sync.onResponse(LossSync.REPLY))

        val first = sync.next(center, losses)!!
        sync.sent(first, 10)
        assertNull(sync.next(center, losses))  // one window in flight at a time
        assertTrue(sync.onResponse("LOSS:OK"))
        assertNull(sync.next(center, losses))  // unchanged: nothing to send

        val moved = sync.next(SectorId(1964, -3825), losses)
        assertTrue(moved != null && moved != first)
    }

    @Test fun olderFirmwareGetsNothing() {
        val sync = LossSync()
        sync.probeSent(0)
        assertTrue(sync.onResponse("ERR:UNKNOWN_COMMAND"))
        assertEquals(LossSync.State.UNSUPPORTED, sync.state)
        assertNull(sync.next(center, mapOf(center to loss(600))))

        val silent = LossSync()
        silent.probeSent(0)
        silent.tick(LossSync.TIMEOUT_MS)
        assertEquals(LossSync.State.UNSUPPORTED, silent.state)
    }

    @Test fun lostWindowIsResentAndNewSessionStartsOver() {
        val sync = LossSync()
        sync.probeSent(0); sync.onResponse(LossSync.REPLY)
        val losses = mapOf(center to loss(120))
        sync.sent(sync.next(center, losses)!!, 100)
        sync.tick(100 + LossSync.TIMEOUT_MS)
        assertTrue(sync.next(center, losses) != null)  // no LOSS:OK: try again

        val again = sync.next(center, losses)!!
        sync.sent(again, 200); sync.onResponse("LOSS:OK")
        sync.handover()  // the Activity/service may have sent since
        assertEquals(LossSync.State.SUPPORTED, sync.state)
        assertEquals(again, sync.next(center, losses))

        sync.reset()
        assertTrue(sync.shouldProbe)
        assertFalse(sync.onResponse("LOSS:OK"))  // nothing in flight
    }
}
