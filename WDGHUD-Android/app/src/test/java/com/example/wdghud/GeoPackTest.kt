package com.example.wdghud

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class GeoPackTest {
    // WatchGeoPackets.build() parses JSON via Android's org.json, which is a
    // stub in JVM unit tests; packLevels() holds the packing logic.

    /** Levels the watch would end up with, from either packet format. */
    private fun levelsOf(packets: List<String>): Map<Int, Int> {
        val out = sortedMapOf<Int, Int>()
        packets.forEach { p ->
            when {
                p.startsWith("K,R,") -> p.removePrefix("K,R,").split(',').let { out[it[0].toInt()] = it[1].toInt() }
                p.startsWith("K,P,") -> p.removePrefix("K,P,").split(',').chunked(2)
                    .forEach { (l, c) -> assertTrue(out.put(l.toInt(), c.toInt()) == null) }
            }
        }
        return out
    }

    @Test fun packedCarriesTheSameLevelsInFarFewerPackets() {
        // A busy sector: 60 AP levels used to be 60 ACKed K,R packets.
        val levels = (1..60).associateWith { it * 37 }.toSortedMap()
        val packed = WatchGeoPackets.packLevels(levels)
        assertEquals(levels, levelsOf(packed))
        assertTrue("expected far fewer packets, got ${packed.size}", packed.size <= 6)
        assertTrue(packed.all { it.startsWith("K,P,") })
    }

    @Test fun everyPackedPacketFitsTheWatchLimits() {
        // Worst case: largest counts, all 255 levels.
        val levels = (1..255).associateWith { Int.MAX_VALUE / 255 }
        val packets = WatchGeoPackets.packLevels(levels.toSortedMap())
        packets.forEach { p ->
            assertTrue(p.length <= WatchGeoPackets.MAX_PACKED_LENGTH)
            assertTrue((p.removePrefix("K,P,").split(',').size / 2) <= WatchGeoPackets.MAX_PACKED_PAIRS)
        }
        assertEquals(levels, levelsOf(packets))
    }

    @Test fun pairCapAppliesWithTinyNumbers() {
        val levels = (1..100).associateWith { 1 }.toSortedMap()
        val packets = WatchGeoPackets.packLevels(levels)
        assertTrue(packets.all { it.removePrefix("K,P,").split(',').size / 2 <= 32 })
        assertEquals(levels, levelsOf(packets))
    }

    @Test fun emptySectorHasNoLevelPackets() {
        assertTrue(WatchGeoPackets.packLevels(emptyMap()).isEmpty())
    }

    @Test fun packedAckIsKpOk() {
        assertEquals("KP:OK", WatchGeoPackets.expectedAck("K,P,1,2"))
        assertEquals("KR:OK", WatchGeoPackets.expectedAck("K,R,1,2"))
    }

    @Test fun probeSupportedUnsupportedAndTimeout() {
        val p = GeoPackProbe()
        assertTrue(p.pending); assertTrue(p.shouldSend)
        // Nothing is consumed before the query is sent.
        assertFalse(p.onResponse(GeoPackProbe.REPLY))
        p.sent(1_000L)
        assertFalse(p.shouldSend); assertTrue(p.pending)
        assertFalse(p.onResponse("KB:OK")) // geo ACKs pass through
        assertTrue(p.onResponse(GeoPackProbe.REPLY))
        assertTrue(p.supported); assertFalse(p.pending)

        val old = GeoPackProbe()
        old.sent(0L)
        assertTrue(old.onResponse("ERR:UNKNOWN_COMMAND"))
        assertFalse(old.supported); assertFalse(old.pending)

        val silent = GeoPackProbe()
        silent.sent(0L)
        silent.tick(GeoPackProbe.TIMEOUT_MS - 1)
        assertTrue(silent.pending)
        silent.tick(GeoPackProbe.TIMEOUT_MS)
        assertFalse(silent.pending); assertFalse(silent.supported)

        p.reset()
        assertTrue(p.shouldSend); assertFalse(p.supported)
    }
}
