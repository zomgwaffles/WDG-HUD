package com.example.wdghud

import kotlin.math.floor

/**
 * Phone copy of the watch 3x3 HUD (WDGHeadsUp/src/Display.cpp draw3x3Screen
 * and draw3x3Tile, GeoSectorCache.cpp assignVisible). Pure rules, no UI.
 *
 * The phone draws what IT holds; the watch draws what it was sent. Same
 * picture on both = all good. "?" on the phone = the phone has no data for
 * that sector (a fetch problem). Data on the phone but "?" on the watch = the
 * watch was not updated.
 */
internal object PhoneHudMirror {
    /** RGB565, as the watch uses them. */
    const val BG = 0x0000
    const val PANEL = 0x1082
    const val WHITE = 0xFFFF
    const val GREY = 0x8410
    const val YELLOW_AP = 0xFFE0
    const val CYAN_AP = 0x07FF

    data class Tile(
        /** False draws the watch's grey "?" / UNKNOWN tile. */
        val available: Boolean,
        val total: Long = 0,
        val frame565: Int = GREY,
        /** 0 = none; else 1..10, drawn as the top-right square. */
        val hardestTier: Int = 0,
        /** Up to three (tier, count), most APs first; watch tie order. */
        val topTiers: List<Pair<Int, Long>> = emptyList(),
        /** Phone-only marker: WDGWars request for this sector in flight. */
        val fetching: Boolean = false,
        /** Verified gang name as the watch is sent it: a name, UNCLAIMED or UNKNOWN. */
        val gang: String = "UNKNOWN",
        /** Full level histogram, for SECTOR INTEL. */
        val levels: Map<Int, Long> = emptyMap()
    )

    /** Display.cpp tierColor(). */
    fun tierColor565(tier: Int): Int = when (tier) {
        1 -> 0x7CD6; 2 -> 0x06FE; 3 -> 0x2F4E; 4 -> 0xFF05; 5 -> 0xFC85
        6 -> 0xF9E8; 7 -> 0xFA36; 8 -> 0xB35F; 9 -> 0x7ABF; 10 -> WHITE
        else -> GREY
    }

    /** RGB565 -> opaque ARGB8888 for Android drawing. */
    fun argb(c565: Int): Int {
        val r = (c565 shr 11) and 31
        val g = (c565 shr 5) and 63
        val b = c565 and 31
        return (0xFF shl 24) or ((r * 255 / 31) shl 16) or ((g * 255 / 63) shl 8) or (b * 255 / 31)
    }

    /** Tier sums: T1 = L1-10 ... T10 = L91+ (levels above 100 count as T10). */
    fun tierCounts(levels: Map<Int, Long>): LongArray {
        val counts = LongArray(11)
        levels.forEach { (level, count) ->
            if (level in 1..255 && count > 0) counts[minOf((level - 1) / 10 + 1, 10)] += count
        }
        return counts
    }

    /** assignVisible(): top three tiers, the same insertion and tie order. */
    fun topTiers(counts: LongArray): List<Pair<Int, Long>> {
        val best = IntArray(3)
        for (tier in 1..10) if (counts[tier] > 0) {
            for (j in 0 until 3) if (best[j] == 0 || counts[tier] > counts[best[j]]) {
                for (k in 2 downTo j + 1) best[k] = best[k - 1]
                best[j] = tier
                break
            }
        }
        return best.filter { it > 0 }.map { it to counts[it] }
    }

    fun hardestTier(counts: LongArray): Int = (10 downTo 1).firstOrNull { counts[it] > 0 } ?: 0

    fun tile(levels: Map<Int, Long>?, total: Long?, frame565: Int, fetching: Boolean,
             gang: String = "UNKNOWN"): Tile {
        if (levels == null || total == null || total < 0) return Tile(available = false, fetching = fetching)
        val counts = tierCounts(levels)
        return Tile(true, total, frame565, hardestTier(counts), topTiers(counts), fetching, gang, levels)
    }

    // ---- 5x5 (Display.cpp draw5x5Tile) ----

    /** The 5x5 shows ONE tier: most APs, lower tier on ties (strict '>'). 0 = EMPTY. */
    fun dominantTier(counts: LongArray): Int {
        var dominant = 0
        for (tier in 1..10) if (counts[tier] > 0 && (dominant == 0 || counts[tier] > counts[dominant])) dominant = tier
        return dominant
    }

    fun fiveTotalSize(total: Long): Int = if (total.toString().length <= 5) 2 else 1

    /** Slot 0..24 -> (north delta, east delta); slot 12 is the GPS center. */
    fun fiveOffset(slot: Int): Pair<Int, Int> = (2 - slot / 5) to (slot % 5 - 2)

    // ---- SECTOR INTEL (Display.cpp drawDetailScreen) ----

    fun maxLevel(levels: Map<Int, Long>): Int =
        levels.filter { (l, c) -> l in 1..255 && c > 0 }.keys.maxOrNull() ?: 0

    fun maxTier(maxLevel: Int): Int = if (maxLevel == 0) 0 else minOf(10, (maxLevel - 1) / 10 + 1)

    fun maxLevelLabel(maxLevel: Int): String = String.format(java.util.Locale.ROOT, "MAX LEVEL: L%02d", maxLevel)

    data class IntelRow(val tier: Int, val label: String, val count: Long)

    /** Every populated tier, T1 first; T10 reads "T10 L91+" once anything is above L100. */
    fun intelRows(levels: Map<Int, Long>): List<IntelRow> {
        val counts = tierCounts(levels)
        val top = maxLevel(levels)
        return (1..10).filter { counts[it] > 0 }.map { tier ->
            val label = if (tier == 10 && top > 100) "T10 L91+"
                else String.format(java.util.Locale.ROOT, "T%d L%02d-L%02d", tier, (tier - 1) * 10 + 1, tier * 10)
            IntelRow(tier, label, counts[tier])
        }
    }

    /** Row spacing: 26 px, squeezed so the list ends by y=423. */
    fun intelStride(rows: Int): Int = if (rows <= 1) 26 else minOf(26, (423 - 212) / (rows - 1))

    fun knownGang(name: String): Boolean = name.isNotEmpty() && name != "UNKNOWN" && name != "UNCLAIMED"

    data class GangLines(val size: Int, val line1: String, val line2: String?)

    /** Gang name text size and balanced whole-word wrap, as the watch picks them. */
    fun gangLines(name: String): GangLines {
        val gang = name.ifEmpty { "UNKNOWN" }
        val n = gang.length
        fun balanced(limit: Int): Int {
            var best = 0
            var closest = n + 1
            for (i in 1 until n - 1) {
                if (gang[i] != ' ' || gang[i - 1] == ' ') continue
                var start2 = i + 1
                while (start2 < n && gang[start2] == ' ') start2++
                if (start2 == n || i > limit || n - start2 > limit) continue
                val diff = kotlin.math.abs(i - (n - start2))
                if (best == 0 || diff < closest) { best = i; closest = diff }
            }
            return best
        }
        var size = 2
        var split = 0
        if (n > 16) {
            split = balanced(30)
            if (split == 0) { size = 1; split = balanced(60) }
        }
        if (split == 0 && n > 30) size = 1
        if (split == 0 && n > 60) split = n / 2
        if (split == 0) return GangLines(size, gang, null)
        return GangLines(size, gang.substring(0, split), gang.substring(split).trimStart(' '))
    }

    /** tickLiveHeading(): eight octants; only a valid bearing at >= 5 mph moves it. */
    fun nextHeading(current: Int, bearing: Float?, speedMph: Double): Int {
        if (bearing == null || speedMph < 5.0) return current
        return floor((bearing + 22.5) / 45.0).toInt().mod(8)
    }

    /** Short age for the status line: 45s, 12m, 3h, 2d. */
    fun ageLabel(ageMs: Long): String {
        val s = ageMs.coerceAtLeast(0L) / 1000L
        return when {
            s < 60L -> "${s}s"
            s < 3_600L -> "${s / 60L}m"
            s < 86_400L -> "${s / 3_600L}h"
            else -> "${s / 86_400L}d"
        }
    }

    /** "T4:12" text and its size as the watch picks them. */
    fun tierLine(tier: Int, count: Long): String = "T$tier:$count"
    fun tierTextSize(line: String): Int = if (line.length <= 9) 2 else 1
    fun totalTextSize(total: Long): Int = if (total.toString().length > 5) 1 else 2

    /** Center-arrow 22x22 masks from Display.cpp (bit x = column x), N, NE ... NW. */
    val ARROW: Array<IntArray> = arrayOf(
        intArrayOf(0x000C00, 0x001E00, 0x001E00, 0x003F00, 0x003F00, 0x003F00, 0x007F80, 0x007F80, 0x00FFC0, 0x00FFC0, 0x01FFE0,
            0x01FFE0, 0x03FFF0, 0x03FFF0, 0x07FFF8, 0x07FFF8, 0x0FFFFC, 0x0FFFFC, 0x1FFFFE, 0x1FFFFE, 0x3FFFFF, 0x3FFFFF),
        intArrayOf(0x300000, 0x1E0000, 0x1F8000, 0x1FF800, 0x0FFF00, 0x0FFFC0, 0x07FFF8, 0x07FFFF, 0x07FFFE, 0x03FFF0, 0x03FF80,
            0x03FC00, 0x01FC00, 0x01F800, 0x01F800, 0x00F800, 0x00F000, 0x00F000, 0x007000, 0x006000, 0x002000, 0x002000),
        intArrayOf(0x000001, 0x000007, 0x00001E, 0x00007E, 0x0001FC, 0x000FFC, 0x003FF8, 0x00FFF8, 0x03FFF0, 0x0FFFF0, 0x3FFFE0,
            0x3FFFE0, 0x0FFFF0, 0x03FFF0, 0x00FFF8, 0x003FF8, 0x000FFC, 0x0001FC, 0x00007E, 0x00001E, 0x000007, 0x000001),
        intArrayOf(0x002000, 0x002000, 0x006000, 0x007000, 0x00F000, 0x00F000, 0x00F800, 0x01F800, 0x01F800, 0x01FC00, 0x03FC00,
            0x03FF80, 0x03FFF0, 0x07FFFE, 0x07FFFF, 0x07FFF8, 0x0FFFC0, 0x0FFF00, 0x1FF800, 0x1F8000, 0x1E0000, 0x300000),
        intArrayOf(0x3FFFFF, 0x3FFFFF, 0x1FFFFE, 0x1FFFFE, 0x0FFFFC, 0x0FFFFC, 0x07FFF8, 0x07FFF8, 0x03FFF0, 0x03FFF0, 0x01FFE0,
            0x01FFE0, 0x00FFC0, 0x00FFC0, 0x007F80, 0x007F80, 0x003F00, 0x003F00, 0x003F00, 0x001E00, 0x001E00, 0x000C00),
        intArrayOf(0x000100, 0x000100, 0x000180, 0x000380, 0x0003C0, 0x0003C0, 0x0007C0, 0x0007E0, 0x0007E0, 0x000FE0, 0x000FF0,
            0x007FF0, 0x03FFF0, 0x1FFFF8, 0x3FFFF8, 0x07FFF8, 0x00FFFC, 0x003FFC, 0x0007FE, 0x00007E, 0x00001E, 0x000003),
        intArrayOf(0x200000, 0x380000, 0x1E0000, 0x1F8000, 0x0FE000, 0x0FFC00, 0x07FF00, 0x07FFC0, 0x03FFF0, 0x03FFFC, 0x01FFFF,
            0x01FFFF, 0x03FFFC, 0x03FFF0, 0x07FFC0, 0x07FF00, 0x0FFC00, 0x0FE000, 0x1F8000, 0x1E0000, 0x380000, 0x200000),
        intArrayOf(0x000003, 0x00001E, 0x00007E, 0x0007FE, 0x003FFC, 0x00FFFC, 0x07FFF8, 0x3FFFF8, 0x1FFFF8, 0x03FFF0, 0x007FF0,
            0x000FF0, 0x000FE0, 0x0007E0, 0x0007E0, 0x0007C0, 0x0003C0, 0x0003C0, 0x000380, 0x000180, 0x000100, 0x000100)
    )
    val ARROW_CENTER_X = intArrayOf(207, 272, 272, 272, 207, 142, 142, 142)
    val ARROW_CENTER_Y = intArrayOf(195, 195, 254, 313, 313, 313, 254, 195)

    // ---- GANG / MEMBERS (Display.cpp drawTeamScreen, drawMembersScreen) ----

    /** teamNumber(): negative = unknown, drawn as "--". */
    fun teamNumber(value: Long): String = if (value < 0) "--" else value.toString()

    /** Gang name colour as the watch gets it: #RRGGBB -> RGB565, cyan when none. */
    fun teamColor565(hex: String): Int {
        if (!Regex("^#[0-9A-Fa-f]{6}$").matches(hex)) return CYAN_AP
        val rgb = hex.substring(1).toInt(16)
        return (((rgb shr 19) and 31) shl 11) or (((rgb shr 10) and 63) shl 5) or ((rgb shr 3) and 31)
    }

    /** teamNameAt(): size 2 up to 26 chars, else size 1; wraps at the last space within 27 / 54. */
    fun teamNameLines(name: String): GangLines {
        val size = if (name.length > 26) 1 else 2
        val chars = if (size == 2) 27 else 54
        if (name.length <= chars) return GangLines(size, name, null)
        var split = chars
        while (split > 1 && name[split] != ' ') split--
        if (split <= 1) split = chars
        return GangLines(size, name.substring(0, split), name.substring(split).trimStart(' '))
    }

    /** RANK row y: lower when the name wrapped onto two lines. MEMBERS sits 27 px below. */
    fun teamRankY(name: String): Int {
        val nameChars = if (name.length > 26) 54 else 27
        return if (name.length > nameChars) 124 else 105
    }

    /** The phone sends the watch 4 members per page (TeamProfileWire.PAGE_SIZE). */
    fun memberPages(memberCount: Int): Int = maxOf(1, (memberCount + TeamProfileWire.PAGE_SIZE - 1) / TeamProfileWire.PAGE_SIZE)

    fun roleName(role: Int): String = when (role) { 1 -> "OFFICER"; 2 -> "OWNER"; else -> "MEMBER" }
}
