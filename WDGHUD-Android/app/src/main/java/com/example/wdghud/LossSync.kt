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
 * (MyLosses.level: 0 none .. 4 red). The window clears the HUD's loss details;
 * then each sector of the window with a loss gets one detail for Sector Intel:
 *
 *   LOSSD,<north>,<east>,<L|S>,<apsLost>,<flips>,<ownerAps>,<color565|->,<ageSec|->,<owner>,<attacker>
 *
 * Everything is sent again only when it changes (the age alone is not a change;
 * the HUD counts it on), one message at a time, each acknowledged by the HUD.
 */
internal class LossSync {
    enum class State { UNKNOWN, PROBING, SUPPORTED, UNSUPPORTED }

    var state = State.UNKNOWN
        private set
    private var probeSentAtMs = 0L
    /** Window plus the set of sectors with losses: a change resends all. */
    private var deliveredWindow: String? = null
    private val deliveredDetails = HashSet<String>()
    private var inFlight: Pending? = null
    private var inFlightAtMs = 0L

    /** What a message stands for: [key] marks it delivered once acknowledged. */
    class Pending(val packet: String, internal val key: String, internal val window: Boolean)

    val shouldProbe: Boolean get() = state == State.UNKNOWN
    fun probeSent(nowMs: Long) { state = State.PROBING; probeSentAtMs = nowMs }

    /** The next message to send, or null when there is nothing new (or no support). */
    fun next(center: SectorId?, losses: Map<SectorId, MyLosses.Loss>,
             nowEpochMs: Long = System.currentTimeMillis()): Pending? {
        if (state != State.SUPPORTED || inFlight != null || center == null) return null
        val window = window(center)
        val inWindow = window.mapNotNull { id -> losses[id]?.let { id to it } }
        val windowKey = packet(center, losses) + inWindow.joinToString("") { (id, _) -> "|${id.north},${id.east}" }
        if (windowKey != deliveredWindow) return Pending(packet(center, losses), windowKey, true)
        for ((id, loss) in inWindow) {
            val key = detailKey(id, loss)
            if (key !in deliveredDetails) return Pending(detail(id, loss, nowEpochMs), key, false)
        }
        return null
    }

    fun sent(pending: Pending, nowMs: Long) { inFlight = pending; inFlightAtMs = nowMs }

    /** Returns true if [message] answered the probe or a window/detail (consume it). */
    fun onResponse(message: String): Boolean {
        if (state == State.PROBING) {
            when (message) {
                REPLY -> { state = State.SUPPORTED; return true }
                "ERR:UNKNOWN_COMMAND" -> { state = State.UNSUPPORTED; return true }
            }
        }
        val pending = inFlight ?: return false
        if (pending.window) {
            // INVALID is not retried as is: the same window would be refused again.
            if (message != "LOSS:OK" && message != "LOSS:INVALID") return false
            deliveredWindow = pending.key
            deliveredDetails.clear()  // the HUD dropped its details for the new window
        } else {
            // ERR:UNKNOWN_COMMAND: firmware with markers but no details (H8.39).
            if (message != "LOSSD:OK" && message != "LOSSD:INVALID" && message != "LOSSD:FULL" &&
                message != "ERR:UNKNOWN_COMMAND") return false
            deliveredDetails += pending.key
        }
        inFlight = null
        return true
    }

    /** Timeouts: no probe answer means older firmware; a lost message is resent. */
    fun tick(nowMs: Long) {
        if (state == State.PROBING && nowMs - probeSentAtMs >= TIMEOUT_MS) state = State.UNSUPPORTED
        if (inFlight != null && nowMs - inFlightAtMs >= TIMEOUT_MS) inFlight = null
    }

    /** The other side of the app (Activity or service) may have sent since: send everything again. */
    fun handover() {
        deliveredWindow = null
        deliveredDetails.clear()
        inFlight = null
    }

    /** New BLE session: the HUD may have been reflashed or rebooted. */
    fun reset() {
        state = State.UNKNOWN
        probeSentAtMs = 0L
        handover()
    }

    companion object {
        const val QUERY = "LOSS?"
        const val REPLY = "LOSS,1"
        const val TIMEOUT_MS = 2_500L
        private const val RADIUS = 2
        private const val NAME_MAX = 24

        /** The 5x5 around [center], north row first, west to east. */
        private fun window(center: SectorId): List<SectorId> =
            (0..2 * RADIUS).flatMap { row ->
                (0..2 * RADIUS).map { col -> SectorId(center.north + RADIUS - row, center.east + col - RADIUS) }
            }

        fun packet(center: SectorId, losses: Map<SectorId, MyLosses.Loss>): String {
            val digits = window(center).joinToString("") { id -> (losses[id]?.let { MyLosses.level(it.apsLost) } ?: 0).toString() }
            return "LOSS,${center.north},${center.east},$digits"
        }

        /** Printable ASCII without commas, upper case, at most 24 characters. */
        fun wireName(name: String?): String =
            (name ?: "").uppercase(java.util.Locale.ROOT)
                .map { if (it.code in 32..126 && it != ',') it else ' ' }
                .joinToString("").trim().take(NAME_MAX).trim()

        private fun clamp(v: Long): Long = v.coerceIn(0L, Int.MAX_VALUE.toLong())

        /** The detail without its age: what decides whether it must be sent again. */
        private fun detailKey(id: SectorId, loss: MyLosses.Loss): String =
            detail(id, loss, null)

        fun detail(id: SectorId, loss: MyLosses.Loss, nowEpochMs: Long?): String {
            val status = if (loss.status == MyLosses.Status.LOST) "L" else "S"
            val color = loss.attackerColor565?.takeIf { it in 0..0xFFFF }?.toString() ?: "-"
            val age = if (nowEpochMs == null) "?" else loss.lastLossEpochMs
                ?.let { clamp((nowEpochMs - it) / 1000L).toString() } ?: "-"
            val owner = wireName(loss.owner).ifEmpty { "UNKNOWN" }
            return "LOSSD,${id.north},${id.east},$status,${clamp(loss.apsLost)},${clamp(loss.flips.toLong())}," +
                "${clamp(loss.ownerAps)},$color,$age,$owner,${wireName(loss.attacker)}"
        }
    }
}
