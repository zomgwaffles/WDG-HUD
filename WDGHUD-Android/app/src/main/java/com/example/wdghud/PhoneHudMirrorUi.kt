package com.example.wdghud

import android.graphics.Paint
import android.graphics.Typeface
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.nativeCanvas
import com.example.wdghud.PhoneHudMirror as M

/**
 * Draws the watch 3x3 HUD screen (410 x 490 watch pixels) scaled to the
 * phone width, using the watch's own coordinates from Display.cpp.
 */
@Composable
internal fun PhoneHudScreen(tiles: List<M.Tile>?, heading: Int) {
    Canvas(Modifier.fillMaxWidth().aspectRatio(WATCH_W / WATCH_H)) {
        val k = size.width / WATCH_W
        drawRect(Color(M.argb(M.BG)))
        // Header: "WDG // HUD", cyan, built-in font size 3, centered at y=7.
        watchText("WDG // HUD", 3, M.CYAN_AP, k, centerIn = 0f to WATCH_W, y = 7f)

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
}

private const val WATCH_W = 410f
private const val WATCH_H = 490f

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
