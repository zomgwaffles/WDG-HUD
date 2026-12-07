package com.example.wdghud

import android.graphics.Paint
import android.graphics.Typeface
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.clipToBounds
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.translate
import androidx.compose.ui.graphics.nativeCanvas
import com.example.wdghud.PhoneHudMirror as M

/**
 * The watch screens the phone copies: 3x3, 5x5 and SECTOR INTEL. Tap a tile
 * for its SECTOR INTEL (as on the watch); tap SECTOR INTEL to go back.
 * [tiles25] is the 5x5 around the GPS sector, north row first, west to east.
 */
@Composable
internal fun PhoneHudPanel(tiles25: List<M.Tile>?, heading: Int) {
    var five by rememberSaveable { mutableStateOf(false) }
    // -1 = grid; else the 5x5 slot shown in SECTOR INTEL (follows GPS, like the watch).
    var intelSlot by rememberSaveable { mutableStateOf(-1) }
    Column {
        // 3x3 on the left edge, 5x5 on the right. Tapping SECTOR INTEL goes back.
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically) {
            HudChip("3×3", !five && intelSlot < 0) { five = false; intelSlot = -1 }
            HudRowLabel("GRID")
            HudChip("5×5", five && intelSlot < 0) { five = true; intelSlot = -1 }
        }
        Spacer(Modifier.height(12.dp))
        // The app already shows "WDG // HUD", so the grids skip the watch title
        // strip; every watch coordinate below it is unchanged.
        val cropTop = if (intelSlot >= 0) 0f else GRID_CROP_TOP
        // clipToBounds: the cropped title strip must not paint over the buttons above.
        Canvas(Modifier.fillMaxWidth().aspectRatio(WATCH_W / (WATCH_H - cropTop)).clipToBounds()
            .pointerInput(five, intelSlot, tiles25 != null) {
                detectTapGestures { tap ->
                    val k = size.width / WATCH_W
                    val x = tap.x / k
                    val y = tap.y / k + cropTop
                    intelSlot = when {
                        intelSlot >= 0 -> -1
                        tiles25 == null -> -1
                        five -> hit5x5(x, y)
                        else -> hit3x3(x, y).let { if (it < 0) -1 else (it / 3 + 1) * 5 + it % 3 + 1 }
                    }
                }
            }) {
            drawRect(Color(M.argb(M.BG)))
            translate(top = -cropTop * size.width / WATCH_W) { when {
                intelSlot >= 0 -> drawIntel(tiles25?.getOrNull(intelSlot) ?: M.Tile(available = false))
                five -> draw5x5(tiles25)
                else -> draw3x3(tiles25?.let { t -> List(9) { t[(it / 3 + 1) * 5 + it % 3 + 1] } }, heading)
            } }
        }
    }
}

@Composable
private fun HudChip(label: String, on: Boolean, onClick: () -> Unit) {
    val cyan = Color(M.argb(M.CYAN_AP))
    val grey = Color(M.argb(M.GREY))
    val shape = RoundedCornerShape(6.dp)
    // Selected: solid cyan with black text. Other: cyan outline, so both read as buttons.
    Text(label, color = if (on) Color.Black else cyan, fontFamily = FontFamily.Monospace,
        fontSize = 20.sp, fontWeight = FontWeight.Bold,
        modifier = Modifier.clip(shape)
            .background(if (on) cyan else Color.Transparent)
            .border(2.dp, if (on) cyan else grey, shape)
            .clickable(onClick = onClick).padding(horizontal = 26.dp, vertical = 10.dp))
}

@Composable
private fun HudRowLabel(text: String) {
    Text(text, color = Color(M.argb(M.CYAN_AP)), fontFamily = FontFamily.Monospace,
        fontSize = 20.sp, fontWeight = FontWeight.Bold)
}

/** What the phone knows about the operator's gang, for the GANG / MEMBERS screens. */
internal sealed interface GangState {
    /** No snapshot yet: the watch shows NO CACHED GANG. */
    data object NotLoaded : GangState
    /** WDGWars answered 404: NO GANG FOUND. */
    data object NoGang : GangState
    data class Loaded(val team: TeamProfileWire.Team) : GangState
}

/**
 * The watch GANG and MEMBERS screens. INFO / MEMBERS switch between them;
 * on MEMBERS tap the left or right of the bottom row to page, as on the watch.
 * A tap on the GANG INFO screen calls [onBack] (back to the profile card).
 */
@Composable
internal fun PhoneGangPanel(state: GangState, onBack: (() -> Unit)? = null) {
    var members by rememberSaveable { mutableStateOf(false) }
    var page by rememberSaveable { mutableStateOf(0) }
    val count = (state as? GangState.Loaded)?.team?.members?.size ?: 0
    val pages = M.memberPages(count)
    if (page >= pages) page = pages - 1
    Column {
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically) {
            HudChip("INFO", !members) { members = false }
            HudRowLabel("GANG")
            HudChip("MEMBERS", members) { members = true }
        }
        Spacer(Modifier.height(12.dp))
        Canvas(Modifier.fillMaxWidth().aspectRatio(WATCH_W / WATCH_H).clipToBounds()
            .pointerInput(members, pages, onBack != null) {
                detectTapGestures { tap ->
                    if (!members) { onBack?.invoke(); return@detectTapGestures }
                    val k = size.width / WATCH_W
                    val x = tap.x / k
                    val y = tap.y / k
                    if (y < 425) return@detectTapGestures
                    when {
                        x < 160 -> members = false          // "< TEAM"
                        x < 260 -> if (page > 0) page--     // "<"
                        else -> if (page + 1 < pages) page++ // ">"
                    }
                }
            }) {
            drawRect(Color(M.argb(M.BG)))
            if (members) drawMembers(state, page, pages) else drawGang(state)
        }
    }
}

private fun DrawScope.gangName(team: TeamProfileWire.Team, y: Float, k: Float) {
    val lines = M.teamNameLines(team.name)
    val color = M.teamColor565(team.color)
    watchText(lines.line1, lines.size, color, k, centerIn = 0f to WATCH_W, y = y)
    lines.line2?.let { watchText(it, lines.size, color, k, centerIn = 0f to WATCH_W, y = y + 20) }
}

/** Display.cpp drawTeamScreen (clock and battery are watch-only). */
private fun DrawScope.drawGang(state: GangState) {
    val k = size.width / WATCH_W
    watchText("GANG", 3, M.CYAN_AP, k, centerIn = 0f to WATCH_W, y = 7f)
    when (state) {
        GangState.NoGang -> watchText("NO GANG FOUND", 2, M.YELLOW_AP, k, x = 112f, y = 207f)
        GangState.NotLoaded -> watchText("NO CACHED GANG", 2, M.GREY, k, centerIn = 0f to WATCH_W, y = 207f)
        is GangState.Loaded -> {
            val team = state.team
            gangName(team, 78f, k)
            val rankY = M.teamRankY(team.name).toFloat()
            listOf(Triple("RANK:", team.rank.toLong(), rankY),
                Triple("MEMBERS:", team.members.size.toLong(), rankY + 27)).forEach { (label, value, y) ->
                val number = M.teamNumber(value)
                watchText(label, 2, M.WHITE, k, x = 100f, y = y)
                watchText(number, 2, if (label[0] == 'R') M.YELLOW_AP else M.CYAN_AP, k,
                    x = 262f - number.length * 12, y = y)
            }
            rect(M.CYAN_AP, 48f, 188f, 314f, 2f, k)
            listOf("WI-FI" to team.wifi, "BLE" to team.ble, "TOTAL" to team.total, "CREDITS" to team.credits)
                .forEachIndexed { i, (label, value) ->
                    val y = 213f + i * 42
                    val number = M.teamNumber(value)
                    watchText(label, 2, M.WHITE, k, x = 100f, y = y)
                    watchText(number, 2, M.CYAN_AP, k, x = 324f - number.length * 12, y = y)
                }
        }
    }
    drawCircuitFrame(k)
}

/** Display.cpp drawMembersScreen, 4 members per page as the phone sends them. */
private fun DrawScope.drawMembers(state: GangState, page: Int, pages: Int) {
    val k = size.width / WATCH_W
    watchText("MEMBERS", 3, M.CYAN_AP, k, centerIn = 0f to WATCH_W, y = 7f)
    val team = (state as? GangState.Loaded)?.team
    if (team != null) {
        gangName(team, 65f, k)
        watchText("RANK: ${M.teamNumber(team.rank.toLong())}", 2, M.YELLOW_AP, k,
            centerIn = 0f to WATCH_W, y = 119f)
        team.members.drop(page * TeamProfileWire.PAGE_SIZE).take(TeamProfileWire.PAGE_SIZE)
            .forEachIndexed { i, member ->
                val y = 145f + i * 34
                watchText(member.username, 2, M.WHITE, k, x = 54f, y = y)
                watchText(M.roleName(member.role), 1, M.YELLOW_AP, k, x = 54f, y = y + 19)
                watchText("AP ${M.teamNumber(member.total)}", 1, M.CYAN_AP, k, x = 270f, y = y + 19)
            }
    } else {
        watchText(if (state == GangState.NoGang) "NO GANG FOUND" else "MEMBERS UNAVAILABLE", 2,
            M.YELLOW_AP, k, centerIn = 0f to WATCH_W, y = 250f)
    }
    watchText("< TEAM", 2, M.CYAN_AP, k, x = 48f, y = 444f)
    if (page > 0) watchText("<", 2, M.CYAN_AP, k, x = 175f, y = 444f)
    if (page + 1 < pages) watchText(">", 2, M.CYAN_AP, k, x = 347f, y = 444f)
    watchText("PAGE ${page + 1}/$pages", 1, M.WHITE, k, x = 218f, y = 449f)
    drawCircuitFrame(k)
}

private fun hit3x3(x: Float, y: Float): Int {
    val col = floatArrayOf(17f, 147f, 277f).indexOfFirst { x >= it && x < it + 120 }
    val row = floatArrayOf(84f, 202f, 320f).indexOfFirst { y >= it && y < it + 105 }
    return if (col < 0 || row < 0) -1 else row * 3 + col
}

private fun hit5x5(x: Float, y: Float): Int {
    val col = (0 until 5).indexOfFirst { x >= 22 + it * 74 && x < 22 + it * 74 + 68 }
    val row = (0 until 5).indexOfFirst { y >= 85 + it * 69 && y < 85 + it * 69 + 61 }
    return if (col < 0 || row < 0) -1 else row * 5 + col
}

/**
 * Draws the watch 3x3 HUD screen (410 x 490 watch pixels) scaled to the
 * phone width, using the watch's own coordinates from Display.cpp.
 */
private fun DrawScope.draw3x3(tiles: List<M.Tile>?, heading: Int) {
    val k = size.width / WATCH_W
    drawRect(Color(M.argb(M.BG)))
    // No "WDG // HUD" title on the phone (cropped off; the app header has it).

    val xs = floatArrayOf(17f, 147f, 277f)
    val ys = floatArrayOf(84f, 202f, 320f)
    for (row in 0 until 3) for (col in 0 until 3) {
        val tile = tiles?.getOrNull(row * 3 + col) ?: M.Tile(available = false)
        drawTile(tile, xs[col], ys[row], k)
    }

    // Ten tier swatches at y=451, 30 px apart, 9 px squares.
    val x0 = (WATCH_W - 9 * 30) / 2f
    for (i in 0 until 10) {
        val cx = x0 + i * 30
        drawRect(Color(M.argb(M.tierColor565(i + 1))),
            Offset((cx - 4) * k, 451 * k), Size(9 * k, 9 * k))
    }
    // Footer rule and caption.
    drawRect(Color(M.argb(M.GREY)), Offset(12 * k, 464 * k), Size(386 * k, maxOf(1f, k)))
    watchText(if (tiles != null) "SECTOR MATRIX // LIVE" else "AWAITING SECTOR UPLINK",
        1, M.GREY, k, x = 16f, y = 477f)

    // Course arrow last, above everything, as on the watch.
    if (tiles != null) drawArrow(heading, k)
}

private const val WATCH_W = 410f
private const val WATCH_H = 490f
/** Watch title strip above the grids (tiles start at y=84), left off on the phone. */
private const val GRID_CROP_TOP = 74f

private val monoPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply { typeface = Typeface.MONOSPACE }

/**
 * Text in the watch's built-in 6x8 font metrics: each character is 6*size
 * watch pixels wide and 8*size tall, positioned by its top-left corner.
 */
private fun DrawScope.watchText(
    text: String, size: Int, color565: Int, k: Float,
    x: Float = 0f, y: Float, centerIn: Pair<Float, Float>? = null
) {
    val width = text.length * 6f * size
    val left = centerIn?.let { (a, b) -> a + (b - a - width) / 2f } ?: x
    monoPaint.color = M.argb(color565)
    monoPaint.textSize = 8f * size * k * 1.15f
    monoPaint.textScaleX = 1f
    val measured = monoPaint.measureText(text)
    if (measured > 0f) monoPaint.textScaleX = width * k / measured
    // Baseline sits about 7/8 of the glyph cell below its top.
    drawContext.canvas.nativeCanvas.drawText(text, left * k, (y + 7f * size) * k, monoPaint)
}

private fun DrawScope.drawTile(tile: M.Tile, x: Float, y: Float, k: Float) {
    val frame = if (tile.available) tile.frame565 else M.GREY
    // 118x103 tile at (x+1, y+1): panel fill, 3 px rounded frame (radius 5).
    val origin = Offset((x + 1) * k, (y + 1) * k)
    val box = Size(118 * k, 103 * k)
    drawRoundRect(Color(M.argb(M.PANEL)), origin, box, CornerRadius(5 * k))
    drawRoundRect(Color(M.argb(frame)), Offset((x + 2.5f) * k, (y + 2.5f) * k),
        Size(115 * k, 100 * k), CornerRadius(4 * k), style = Stroke(width = 3 * k))
    if (!tile.available) {
        watchText("?", 3, M.YELLOW_AP, k, x = x + 51, y = y + 23)
        watchText("UNKNOWN", 1, M.YELLOW_AP, k, x = x + 36, y = y + 72)
    } else {
        if (tile.hardestTier > 0)
            drawRect(Color(M.argb(M.tierColor565(tile.hardestTier))),
                Offset((x + 120 - 18) * k, (y + 11) * k), Size(8 * k, 8 * k))
        val total = tile.total.toString()
        watchText(total, M.totalTextSize(tile.total), M.WHITE, k, centerIn = x to x + 120, y = y + 12)
        tile.topTiers.forEachIndexed { slot, (tier, count) ->
            val line = M.tierLine(tier, count)
            watchText(line, M.tierTextSize(line), M.tierColor565(tier), k,
                centerIn = x to x + 120, y = y + 40 + slot * 17)
        }
    }
    // Phone-only: the phone is asking WDGWars for this sector right now.
    if (tile.fetching) watchText("↓", 2, M.CYAN_AP, k, x = x + 8, y = y + 8)
}

private fun DrawScope.drawArrow(octant: Int, k: Float) {
    val dir = octant.mod(8)
    val x0 = M.ARROW_CENTER_X[dir] - 11
    val y0 = M.ARROW_CENTER_Y[dir] - 12
    val cyan = Color(M.argb(M.CYAN_AP))
    val mask = M.ARROW[dir]
    for (row in 0 until 22) {
        val bits = mask[row]
        var col = 0
        while (col < 22) {
            while (col < 22 && (bits and (1 shl col)) == 0) col++
            val start = col
            while (col < 22 && (bits and (1 shl col)) != 0) col++
            if (col > start) drawRect(cyan, Offset((x0 + start) * k, (y0 + row) * k),
                Size((col - start) * k, k + 0.5f))
        }
    }
}

private fun DrawScope.rect(color565: Int, x: Float, y: Float, w: Float, h: Float, k: Float) {
    if (w > 0 && h > 0) drawRect(Color(M.argb(color565)), Offset(x * k, y * k), Size(w * k, h * k))
}

private fun DrawScope.paletteAndFooter(k: Float, footer: String?) {
    val x0 = (WATCH_W - 9 * 30) / 2f
    for (i in 0 until 10) rect(M.tierColor565(i + 1), x0 + i * 30 - 4, 451f, 9f, 9f, k)
    if (footer != null) {
        rect(M.GREY, 12f, 464f, 386f, maxOf(1f, 1f / k), k)
        watchText(footer, 1, M.GREY, k, x = 16f, y = 477f)
    }
}

/** Display.cpp draw5x5Screen / draw5x5Tile. */
private fun DrawScope.draw5x5(tiles: List<M.Tile>?) {
    val k = size.width / WATCH_W
    drawRect(Color(M.argb(M.BG)))
    val w = 68f
    val h = 61f
    for (slot in 0 until 25) {
        val tile = tiles?.getOrNull(slot) ?: M.Tile(available = false)
        val x = 22f + (slot % 5) * 74
        val y = 85f + (slot / 5) * 69
        val edge = if (tile.available) tile.frame565 else M.GREY
        rect(edge, x + 2, y, w - 4, 2f, k)
        rect(edge, x, y + 2, 2f, h - 4, k)
        rect(edge, x + w - 2, y + 2, 2f, h - 4, k)
        rect(edge, x + 2, y + h - 2, w - 4, 2f, k)
        rect(M.PANEL, x + 2, y + 2, w - 4, h - 4, k)
        if (!tile.available) {
            watchText("?", 2, M.YELLOW_AP, k, x = x + 28, y = y + 12)
            watchText("UNKNOWN", 1, M.YELLOW_AP, k, x = x + 11, y = y + 38)
        } else {
            val size = M.fiveTotalSize(tile.total)
            watchText(tile.total.toString(), size, M.WHITE, k, centerIn = x to x + w, y = y + 10)
            val counts = M.tierCounts(tile.levels)
            val dominant = M.dominantTier(counts)
            if (dominant > 0) watchText(M.tierLine(dominant, counts[dominant]), 1, M.tierColor565(dominant), k,
                centerIn = x to x + w, y = y + 39)
            else watchText("EMPTY", 1, M.GREY, k, x = x + 20, y = y + 39)
            if (slot == 12) rect(M.CYAN_AP, x + w / 2 - 4, y + h - 4, 8f, 2f, k)
        }
        if (tile.fetching) watchText("↓", 1, M.CYAN_AP, k, x = x + 5, y = y + 5)
    }
    paletteAndFooter(k, if (tiles != null) "SECTOR MATRIX // LIVE" else "AWAITING SECTOR UPLINK")
}

/** Display.cpp drawDetailScreen (the cached-record path, as when opened from the 5x5). */
private fun DrawScope.drawIntel(tile: M.Tile) {
    val k = size.width / WATCH_W
    drawRect(Color(M.argb(M.BG)))
    watchText("SECTOR INTEL", 3, M.CYAN_AP, k, centerIn = 0f to WATCH_W, y = 7f)
    rect(M.GREY, 20f, 72f, 370f, maxOf(1f, 1f / k), k)

    val gang = if (tile.available) tile.gang else "UNKNOWN"
    val lines = M.gangLines(gang)
    val gangColor = if (tile.available && M.knownGang(gang)) tile.frame565 else M.GREY
    val gangY = if (lines.line2 != null) (if (lines.size == 2) 84f else 91f) else 94f
    watchText(lines.line1, lines.size, gangColor, k, centerIn = 0f to WATCH_W, y = gangY)
    lines.line2?.let {
        watchText(it, lines.size, gangColor, k, centerIn = 0f to WATCH_W,
            y = gangY + if (lines.size == 2) 21 else 13)
    }

    val total = if (tile.available) tile.total else 0L
    watchText("TOTAL AP: $total", 2, M.WHITE, k, centerIn = 0f to WATCH_W, y = 137f)
    val top = M.maxLevel(tile.levels)
    val topTier = M.maxTier(top)
    watchText(M.maxLevelLabel(top), 2, if (topTier > 0) M.tierColor565(topTier) else M.GREY, k,
        centerIn = 0f to WATCH_W, y = 165f)
    rect(M.GREY, 20f, 195f, 370f, maxOf(1f, 1f / k), k)

    val rows = M.intelRows(tile.levels)
    if (rows.isEmpty()) watchText("AWAITING DATA", 2, M.GREY, k, centerIn = 0f to WATCH_W, y = 228f)
    else {
        val widestLabel = rows.maxOf { it.label.length } * 12
        val widestCount = rows.maxOf { it.count.toString().length } * 12
        val block = widestLabel + 12 + 12 + 12 + widestCount
        val xLeft = (410 - block) / 2f
        val xColon = xLeft + widestLabel + 12
        val countRight = xColon + 12 + 12 + widestCount
        val stride = M.intelStride(rows.size)
        rows.forEachIndexed { i, row ->
            val y = 212f + i * stride
            val count = row.count.toString()
            val color = M.tierColor565(row.tier)
            watchText(row.label, 2, color, k, x = xLeft, y = y)
            watchText(":", 2, color, k, x = xColon, y = y)
            watchText(count, 2, color, k, x = countRight - count.length * 12, y = y)
        }
    }
    paletteAndFooter(k, null)
    drawCircuitFrame(k)
}

/** Display.cpp drawSecondaryCircuitFrame: cyan PCB traces around SECTOR INTEL. */
private fun DrawScope.drawCircuitFrame(k: Float) {
    val trace = 0x05FF
    val accent = M.CYAN_AP
    val faint = 0x03F5
    fun h(x: Int, y: Int, w: Int, c: Int, t: Int = 3) = rect(c, x.toFloat(), y.toFloat(), w.toFloat(), t.toFloat(), k)
    fun v(x: Int, y: Int, hh: Int, c: Int, t: Int = 3) = rect(c, x.toFloat(), y.toFloat(), t.toFloat(), hh.toFloat(), k)
    fun pad(x: Int, y: Int) = rect(accent, x.toFloat(), y.toFloat(), 6f, 6f, k)
    fun diag(ax: Int, ay: Int, bx: Int, by: Int) {
        var x0 = ax; var y0 = ay
        val dx = kotlin.math.abs(bx - x0); val sx = if (x0 < bx) 1 else -1
        val dy = -kotlin.math.abs(by - y0); val sy = if (y0 < by) 1 else -1
        var err = dx + dy
        while (true) {
            rect(accent, x0.toFloat(), y0.toFloat(), 3f, 3f, k)
            if (x0 == bx && y0 == by) break
            val e2 = 2 * err
            if (e2 >= dy) { err += dy; x0 += sx }
            if (e2 <= dx) { err += dx; y0 += sy }
        }
    }
    h(29, 53, 67, trace); h(314, 53, 67, trace)
    diag(29, 53, 16, 66); diag(381, 53, 392, 66)
    v(16, 66, 106, trace); v(16, 193, 198, trace); v(392, 66, 106, trace); v(392, 193, 198, trace)
    v(24, 90, 58, faint, 2); v(384, 90, 58, faint, 2); v(24, 329, 48, faint, 2); v(384, 329, 48, faint, 2)
    diag(16, 171, 28, 184); diag(392, 171, 380, 184)
    h(28, 184, 19, trace); h(363, 184, 18, trace); pad(45, 182); pad(359, 182)
    h(16, 111, 19, trace); h(375, 111, 20, trace); pad(33, 109); pad(371, 109)
    h(16, 347, 17, trace); h(378, 347, 17, trace); pad(31, 345); pad(374, 345)
    diag(16, 391, 36, 426); diag(392, 391, 372, 426)
    h(36, 426, 88, trace); h(286, 426, 88, trace); pad(122, 424); pad(282, 424); pad(96, 51); pad(308, 51)
}
