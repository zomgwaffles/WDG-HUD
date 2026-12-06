package com.example.wdghud

import com.example.wdghud.PhoneHudMirror.PhoneState
import com.example.wdghud.PhoneHudMirror.Record
import com.example.wdghud.PhoneHudMirror.WatchState
import com.example.wdghud.geometry.SectorId
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class PhoneHudMirrorTest {
    private val c = SectorId(1963, -3825)
    private val ttl = 30L * 60_000L
    private val now = 10_000_000L

    private fun tiles(
        records: Map<SectorId, Record> = emptyMap(),
        fetching: SectorId? = null,
        onWatch: Set<SectorId> = emptySet(),
        sending: Set<SectorId> = emptySet()
    ) = PhoneHudMirror.tiles(c, now, ttl, { records[it] }, { it == fetching },
        { it in onWatch }, { it in sending })

    @Test fun nineTilesInWatchOrder() {
        val t = tiles()
        assertEquals(9, t.size)
        // North row first, west to east; same layout as the watch 3x3.
        assertEquals(SectorId(c.north + 1, c.east - 1), t[0].id)
        assertEquals(SectorId(c.north + 1, c.east + 1), t[2].id)
        assertEquals(c, t[4].id)
        assertEquals(SectorId(c.north - 1, c.east + 1), t[8].id)
        assertTrue(t[4].center)
        assertEquals(1, t.count { it.center })
    }

    @Test fun phoneWithoutDataIsADataProblem() {
        val t = tiles().first()
        assertEquals(PhoneState.MISSING, t.phone)
        assertEquals(WatchState.NO_DATA, t.watch)
        assertNull(t.total)
    }

    @Test fun phoneHasDataButWatchDoesNotIsAWatchProblem() {
        val t = tiles(records = mapOf(c to Record(42, now - 60_000L)))[4]
        assertEquals(PhoneState.FRESH, t.phone)
        assertEquals(WatchState.NOT_ON_WATCH, t.watch)
        assertEquals(42L, t.total)
        assertEquals(60_000L, t.ageMs)
    }

    @Test fun watchStatesAndStaleness() {
        val sendingId = SectorId(c.north, c.east + 1)
        val records = mapOf(
            c to Record(5, now - ttl),           // exactly at TTL = stale
            sendingId to Record(7, now - 1_000L)
        )
        val t = tiles(records, onWatch = setOf(c), sending = setOf(sendingId))
        assertEquals(PhoneState.STALE, t[4].phone)
        assertEquals(WatchState.ON_WATCH, t[4].watch) // stale data is still shown
        assertEquals(WatchState.SENDING, t[5].watch)
    }

    @Test fun fetchingIsIndependentOfData() {
        val t = tiles(fetching = c)
        assertTrue(t[4].fetching)
        assertFalse(t[0].fetching)
        assertEquals(WatchState.NO_DATA, t[4].watch)
    }

    @Test fun agesAndSummary() {
        assertEquals("45s", PhoneHudMirror.ageLabel(45_000L))
        assertEquals("12m", PhoneHudMirror.ageLabel(12L * 60_000L))
        assertEquals("3h", PhoneHudMirror.ageLabel(3L * 3_600_000L))
        assertEquals("2d", PhoneHudMirror.ageLabel(2L * 86_400_000L))
        val t = tiles(mapOf(c to Record(1, now)), fetching = SectorId(c.north + 1, c.east))
        assertEquals("PHONE 1/9 · WATCH 0/9 · 1 TO SEND · FETCHING", PhoneHudMirror.summary(t))
    }

    @Test fun futureTimestampCountsAsFresh() {
        // Clock oddities must not show a negative age.
        val t = tiles(mapOf(c to Record(3, now + 5_000L)))[4]
        assertEquals(0L, t.ageMs)
        assertEquals(PhoneState.FRESH, t.phone)
    }
}
