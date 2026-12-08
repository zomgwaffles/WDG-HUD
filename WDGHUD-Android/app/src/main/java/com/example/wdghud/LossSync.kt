package com.example.wdghud

import com.example.wdghud.geometry.SectorId

/**
 * Sends the WDGWars "my losses" grid markers to a HUD that draws them (the CYD).
 *
 * Per connection the phone asks LOSS?; a HUD that draws markers answers LOSS,1,
 * anything else (ERR:UNKNOWN_COMMAND, or no answer) means none are sent. Then
 * one message describes the 5x5 window around the HUD's center:
 *
 *   LOSS,<north>,<east>,<25 digits>
 *
 * Digits run north row first, west to east, one marker level per sector
 * (MyLosses.level: 0 none .. 4 red). A window is sent again only when it
 * changes, and counts as delivered when the HUD answers LOSS:OK.
 */
internal class LossSync {
    enum class State { UNKNOWN, PROBING, SUPPORTED, UNSUPPORTED }

    var state = State.UNKNOWN
        private set
    private var probeSentAtMs = 0L
    private var delivered: String? = null
    private var inFlight: String? = null
    private var inFlightAtMs = 0L

    val shouldProbe: Boolean get() = state == State.UNKNOWN
    fun probeSent(nowMs: Long) { state = State.PROBING; probeSentAtMs = nowMs }

    /** The next window to send, or null when there is nothing new (or no support). */
    fun next(center: SectorId?, losses: Map<SectorId, MyLosses.Loss>): String? {
        if (state != State.SUPPORTED || inFlight != null || center == null) return null
        val packet = packet(center, losses)
        return if (packet == delivered) null else packet
    }

    fun sent(packet: String, nowMs: Long) { inFlight = packet; inFlightAtMs = nowMs }

    /** Returns true if [message] answered the probe or a window (consume it). */
    fun onResponse(message: String): Boolean {
        if (state == State.PROBING) {
            when (message) {
                REPLY -> { state = State.SUPPORTED; return true }
                "ERR:UNKNOWN_COMMAND" -> { state = State.UNSUPPORTED; return true }
            }
        }
        val packet = inFlight ?: return false
        return when (message) {
            "LOSS:OK" -> { delivered = packet; inFlight = null; true }
            // Not retried as is: the same malformed window would be refused again.
            "LOSS:INVALID" -> { delivered = packet; inFlight = null; true }
            else -> false
        }
    }

    /** Timeouts: no probe answer means older firmware; a lost window is resent. */
    fun tick(nowMs: Long) {
        if (state == State.PROBING && nowMs - probeSentAtMs >= TIMEOUT_MS) state = State.UNSUPPORTED
        if (inFlight != null && nowMs - inFlightAtMs >= TIMEOUT_MS) inFlight = null
    }

    /** The other side of the app (Activity or service) may have sent since: send the window again. */
    fun handover() {
        delivered = null
        inFlight = null
    }

    /** New BLE session: the HUD may have been reflashed or rebooted. */
    fun reset() {
        state = State.UNKNOWN
        probeSentAtMs = 0L
        delivered = null
        inFlight = null
    }

    companion object {
        const val QUERY = "LOSS?"
        const val REPLY = "LOSS,1"
        const val TIMEOUT_MS = 2_500L
        private const val RADIUS = 2

        fun packet(center: SectorId, losses: Map<SectorId, MyLosses.Loss>): String {
            val digits = StringBuilder(25)
            for (row in 0..2 * RADIUS) {
                for (col in 0..2 * RADIUS) {
                    val id = SectorId(center.north + RADIUS - row, center.east + col - RADIUS)
                    digits.append(losses[id]?.let { MyLosses.level(it.apsLost) } ?: 0)
                }
            }
            return "LOSS,${center.north},${center.east},$digits"
        }
    }
}
