package com.example.wdghud

import com.example.wdghud.geometry.SectorId
import org.json.JSONObject

/** G5A38: validated AP detail -> atomic single-sector watch-cache transaction.
 *  No packet is generated from failed/incomplete detail or a fabricated sector.
 *  Gang metadata comes from the authenticated territory response where available.
 */
internal object WatchGeoPackets {
    /** Watch command buffer is 112 bytes incl. NUL; leave margin. */
    const val MAX_PACKED_LENGTH = 104
    /** Must not exceed wdg::kMaxPackedLevels in the firmware. */
    const val MAX_PACKED_PAIRS = 32

    /**
     * [packed]: send AP levels as K,P,<lvl>,<n>,<lvl>,<n>... (H7.5 firmware,
     * confirmed by GeoPackProbe) instead of one ACKed K,R per level.
     */
    fun build(
        id: SectorId,
        rawJson: String,
        gangName: String? = null,
        officialColor: String? = null,
        packed: Boolean = false
    ): List<String>? {
        return try {
        val data = JSONObject(rawJson)
        if (!data.optBoolean("ok", true)) return null
        val total = data.optLong("total", -1)
        if (total !in 0..Int.MAX_VALUE.toLong()) return null
        val levels = data.optJSONArray("levels") ?: return null
        var sum = 0L
        val hist = sortedMapOf<Int, Int>()
        for (index in 0 until levels.length()) {
            val entry = levels.optJSONObject(index) ?: return null
            val level = entry.optInt("lvl", 0)
            val count = entry.optLong("c", -1)
            if (level !in 1..255 || count !in 0..Int.MAX_VALUE.toLong() || hist.containsKey(level)) return null
            sum += count
            if (sum > total) return null
            if (count > 0) hist[level] = count.toInt()
        }
        if (sum != total) return null
        val color = frameColor565(gangName, officialColor)
        val ascii = wireGangName(gangName, officialColor)
        val chunks = ascii.chunked(24)
        buildList {
            add("K,B,${id.north},${id.east},$total,${color.toString(16).padStart(4, '0')}")
            chunks.forEachIndexed { part, text -> add("K,N,$part,${chunks.size},$text") }
            if (packed) addAll(packLevels(hist))
            else hist.forEach { (level, count) -> add("K,R,$level,$count") }
            add("K,E")
        }
    } catch (_: Exception) { null }
    }

    // G5A42: authenticated AP counts and gang ownership are independent.
    // Missing/invalid ownership must NEVER discard otherwise valid AP data.
    // Use explicit UNKNOWN + neutral grey until official gang data arrives.
    fun verifiedGangName(gangName: String?, officialColor: String?): String {
        val suppliedName = gangName?.trim()
        val officialColorValid = officialColor != null &&
            officialColor.matches(Regex("#[0-9a-fA-F]{6}"))
        return when {
            suppliedName == "UNCLAIMED" -> "UNCLAIMED"
            suppliedName != null && suppliedName.isNotBlank() && suppliedName != "UNKNOWN" &&
                suppliedName.length <= 96 && officialColorValid -> suppliedName
            else -> "UNKNOWN"
        }
    }

    /** The gang name exactly as the watch receives it: printable ASCII, no commas, 96 chars max. */
    fun wireGangName(gangName: String?, officialColor: String?): String =
        verifiedGangName(gangName, officialColor).map { c ->
            if (c.code in 32..126 && c != ',') c else '?'
        }.joinToString("").ifEmpty { "UNKNOWN" }.take(96)

    /** The RGB565 tile frame color the watch is sent (also used by the phone HUD). */
    fun frameColor565(gangName: String?, officialColor: String?): Int {
        val name = verifiedGangName(gangName, officialColor)
        if (name == "UNCLAIMED" || name == "UNKNOWN") return 0x8410
        // A verified name implies a valid #RRGGBB color.
        val rgb = officialColor!!.substring(1).toInt(16)
        return (((rgb shr 19) and 31) shl 11) or
            (((rgb shr 10) and 63) shl 5) or
            ((rgb shr 3) and 31)
    }

    /** Greedy split of the level histogram into K,P packets within the limits. */
    fun packLevels(hist: Map<Int, Int>): List<String> {
        val out = mutableListOf<String>()
        val current = StringBuilder()
        var pairs = 0
        hist.forEach { (level, count) ->
            val pair = "$level,$count"
            val grown = if (pairs == 0) "K,P,".length + pair.length
                else current.length + 1 + pair.length
            if (pairs > 0 && (grown > MAX_PACKED_LENGTH || pairs >= MAX_PACKED_PAIRS)) {
                out += current.toString()
                current.setLength(0)
                pairs = 0
            }
            if (pairs == 0) current.append("K,P,") else current.append(',')
            current.append(pair)
            pairs++
        }
        if (pairs > 0) out += current.toString()
        return out
    }

    fun expectedAck(packet: String): String = when {
        packet.startsWith("K,P,") -> "KP:OK"
        packet.startsWith("K,B,") -> "KB:OK"
        packet.startsWith("K,N,") -> "KN:OK"
        packet.startsWith("K,R,") -> "KR:OK"
        packet == "K,E" -> "KE:OK"
        else -> "K:INVALID"
    }
}
