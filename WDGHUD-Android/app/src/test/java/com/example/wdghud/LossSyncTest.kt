package com.example.wdghud

import com.example.wdghud.geometry.SectorId
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class LossSyncTest {
    private fun loss(aps: Long, lastMs: Long? = null) =
        MyLosses.Loss(MyLosses.Status.LOST, aps, 1, "OWNER", 0, null, null, lastMs)
    private val center = SectorId(1963, -3825)

    /** Sends whatever [sync] offers and acknowledges it; returns the packets in order. */
    private fun drain(sync: LossSync, center: SectorId, losses: Map<SectorId, MyLosses.Loss>,
                      nowEpochMs: Long = 0L): List<String> {
        val out = ArrayList<String>()
        while (true) {
            val p = sync.next(center, losses, nowEpochMs) ?: return out
            sync.sent(p, 0)
            out += p.packet
            assertTrue(sync.onResponse(if (p.packet.startsWith("LOSSD,")) "LOSSD:OK" else "LOSS:OK"))
        }
    }

    private fun supported() = LossSync().apply { probeSent(0); onResponse(LossSync.REPLY) }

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

    @Test fun detailCarriesWhatSectorIntelShows() {
        val l = MyLosses.Loss(MyLosses.Status.LOST, 61, 3, "Red, Baron", 420, "blue crew",
            0xF800, 1_000_000L)
        assertEquals("LOSSD,1963,-3825,L,61,3,420,63488,7200,RED  BARON,BLUE CREW",
            LossSync.detail(center, l, 1_000_000L + 7_200_000L))
        val s = MyLosses.Loss(MyLosses.Status.SKIRMISH, 12, 1, "", 0, null, null, null)
        assertEquals("LOSSD,1963,-3825,S,12,1,0,-,-,UNKNOWN,", LossSync.detail(center, s, 0L))
        assertEquals(24, LossSync.wireName("x".repeat(40)).length)
    }

    @Test fun windowThenOneDetailPerLossInTheWindow() {
        val sync = supported()
        val losses = mapOf(center to loss(120), SectorId(1964, -3825) to loss(10),
            SectorId(1990, -3825) to loss(900))
        val sent = drain(sync, center, losses)
        assertEquals(3, sent.size)
        assertTrue(sent[0].startsWith("LOSS,"))
        assertTrue(sent[1].startsWith("LOSSD,1964,-3825,"))  // north row first; sub-25 losses too
        assertTrue(sent[2].startsWith("LOSSD,1963,-3825,"))
        assertTrue(drain(sync, center, losses).isEmpty())  // unchanged: nothing to send
    }

    @Test fun onlyChangesAreSentAndAgeAloneIsNoChange() {
        val sync = supported()
        val losses = mapOf(center to loss(120, lastMs = 0L))
        drain(sync, center, losses, nowEpochMs = 60_000L)
        assertTrue(drain(sync, center, losses, nowEpochMs = 900_000L).isEmpty())

        // Same marker level, more AP lost: only that detail.
        val more = mapOf(center to loss(130, lastMs = 0L))
        val sent = drain(sync, center, more)
        assertEquals(1, sent.size); assertTrue(sent[0].startsWith("LOSSD,1963,-3825,L,130,"))

        // A loss gone (even under 25 AP): the window again, which clears the HUD's details.
        val gone = drain(sync, center, emptyMap())
        assertEquals(1, gone.size); assertTrue(gone[0].startsWith("LOSS,"))
    }

    @Test fun oneMessageInFlightAndSupportFirst() {
        val sync = LossSync()
        val losses = mapOf(center to loss(120))
        assertNull(sync.next(center, losses))  // support not known yet
        assertTrue(sync.shouldProbe)
        sync.probeSent(0)
        assertTrue(sync.onResponse(LossSync.REPLY))
        val first = sync.next(center, losses)!!
        sync.sent(first, 10)
        assertNull(sync.next(center, losses))
        assertFalse(sync.onResponse("LOSSD:OK"))  // answers a window, not a detail
        assertTrue(sync.onResponse("LOSS:OK"))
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

        // Markers without details (H8.39): the detail is dropped, not resent forever.
        val h839 = supported()
        val losses = mapOf(center to loss(120))
        h839.sent(h839.next(center, losses)!!, 0); h839.onResponse("LOSS:OK")
        h839.sent(h839.next(center, losses)!!, 0)
        assertTrue(h839.onResponse("ERR:UNKNOWN_COMMAND"))
        assertNull(h839.next(center, losses))
    }

    @Test fun lostMessageIsResentHandoverAndNewSessionStartOver() {
        val sync = supported()
        val losses = mapOf(center to loss(120))
        sync.sent(sync.next(center, losses)!!, 100)
        sync.tick(100 + LossSync.TIMEOUT_MS)
        assertTrue(sync.next(center, losses) != null)  // no LOSS:OK: try again

        drain(sync, center, losses)
        sync.handover()  // the Activity/service may have sent since
        assertEquals(LossSync.State.SUPPORTED, sync.state)
        assertEquals(2, drain(sync, center, losses).size)

        sync.reset()
        assertTrue(sync.shouldProbe)
        assertFalse(sync.onResponse("LOSS:OK"))  // nothing in flight
    }
}
