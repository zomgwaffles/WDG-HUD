package com.example.wdghud

import com.example.wdghud.geometry.SectorId

/**
 * Phone-side mirror of the watch 3x3, for telling "the phone has no data"
 * apart from "the watch was not updated". Pure rules, no Android/UI.
 *
 * Per square it answers three questions:
 *  - phone: does the phone hold a validated record, and how old is it?
 *  - fetching: is the phone requesting this sector from WDGWars right now?
 *  - watch: has the watch ACKed the phone's current record for it?
 */
internal object PhoneHudMirror {
    enum class PhoneState { FRESH, STALE, MISSING }

    enum class WatchState {
        /** Watch ACKed the phone's current record (K,E -> KE:OK). */
        ON_WATCH,
        /** In the BLE queue to the watch right now. */
        SENDING,
        /** Phone has data the watch has not confirmed: a watch-side problem. */
        NOT_ON_WATCH,
        /** Phone has nothing to send yet: a data/fetch problem. */
        NO_DATA
    }

    data class Record(val total: Long, val fetchedAtMs: Long)

    data class Tile(
        val id: SectorId,
        val center: Boolean,
        val total: Long?,
        val ageMs: Long?,
        val phone: PhoneState,
        val fetching: Boolean,
        val watch: WatchState
    )

    /** Nine tiles in watch order: north row first, west to east. */
    fun tiles(
        center: SectorId,
        nowMs: Long,
        ttlMs: Long,
        record: (SectorId) -> Record?,
        fetching: (SectorId) -> Boolean,
        onWatch: (SectorId) -> Boolean,
        sending: (SectorId) -> Boolean
    ): List<Tile> {
        val out = ArrayList<Tile>(9)
        for (dn in 1 downTo -1) for (de in -1..1) {
            val id = SectorId(center.north + dn, center.east + de)
            val r = record(id)
            val age = r?.let { (nowMs - it.fetchedAtMs).coerceAtLeast(0L) }
            val phone = when {
                r == null -> PhoneState.MISSING
                age!! >= ttlMs -> PhoneState.STALE
                else -> PhoneState.FRESH
            }
            val watch = when {
                r == null -> WatchState.NO_DATA
                onWatch(id) -> WatchState.ON_WATCH
                sending(id) -> WatchState.SENDING
                else -> WatchState.NOT_ON_WATCH
            }
            out += Tile(id, dn == 0 && de == 0, r?.total, age, phone, fetching(id), watch)
        }
        return out
    }

    /** Short age for a tile: 45s, 12m, 3h, 2d. */
    fun ageLabel(ageMs: Long): String {
        val s = ageMs / 1000L
        return when {
            s < 60L -> "${s}s"
            s < 3_600L -> "${s / 60L}m"
            s < 86_400L -> "${s / 3_600L}h"
            else -> "${s / 86_400L}d"
        }
    }

    /** One-line summary under the grid. */
    fun summary(tiles: List<Tile>): String {
        val missing = tiles.count { it.phone == PhoneState.MISSING }
        val stale = tiles.count { it.phone == PhoneState.STALE }
        val notOnWatch = tiles.count { it.watch == WatchState.NOT_ON_WATCH || it.watch == WatchState.SENDING }
        val fetching = tiles.count { it.fetching }
        return buildList {
            add("PHONE ${9 - missing}/9")
            if (stale > 0) add("$stale STALE")
            add("WATCH ${tiles.count { it.watch == WatchState.ON_WATCH }}/9")
            if (notOnWatch > 0) add("$notOnWatch TO SEND")
            if (fetching > 0) add("FETCHING")
        }.joinToString(" · ")
    }
}
