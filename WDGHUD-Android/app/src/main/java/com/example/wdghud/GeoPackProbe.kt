package com.example.wdghud

/**
 * H7.5: per-connection check for the watch's packed AP-level command (K,P).
 *
 * The CAPS reply cannot gain a new token (existing builds match it exactly),
 * so the phone asks separately with GEOPACK?. New firmware answers GEOPACK,1;
 * older firmware answers ERR:UNKNOWN_COMMAND (or nothing), and the phone keeps
 * the one-K,R-per-level format. Ask only after CAPS is settled, so the error
 * reply can never be mistaken for a CAPS answer.
 */
internal class GeoPackProbe {
    enum class State { UNKNOWN, PROBING, SUPPORTED, UNSUPPORTED }

    var state = State.UNKNOWN
        private set
    private var sentAtMs = 0L

    /** True while the answer is not known yet; hold cache refills until then. */
    val pending: Boolean get() = state == State.UNKNOWN || state == State.PROBING
    val supported: Boolean get() = state == State.SUPPORTED
    val shouldSend: Boolean get() = state == State.UNKNOWN

    fun sent(nowMs: Long) { state = State.PROBING; sentAtMs = nowMs }

    /** Returns true if [message] was the probe's answer (consume it). */
    fun onResponse(message: String): Boolean {
        if (state != State.PROBING) return false
        return when (message) {
            REPLY -> { state = State.SUPPORTED; true }
            "ERR:UNKNOWN_COMMAND" -> { state = State.UNSUPPORTED; true }
            else -> false
        }
    }

    /** No answer in time: assume older firmware. */
    fun tick(nowMs: Long) {
        if (state == State.PROBING && nowMs - sentAtMs >= TIMEOUT_MS) state = State.UNSUPPORTED
    }

    /** New BLE session: the watch may have been reflashed. */
    fun reset() { state = State.UNKNOWN; sentAtMs = 0L }

    companion object {
        const val QUERY = "GEOPACK?"
        const val REPLY = "GEOPACK,1"
        const val TIMEOUT_MS = 2_500L
    }
}
