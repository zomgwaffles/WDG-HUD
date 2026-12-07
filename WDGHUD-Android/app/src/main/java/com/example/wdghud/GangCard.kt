package com.example.wdghud

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp

/** What the phone knows about the operator's gang (the snapshot it also sends the watch). */
internal sealed interface GangState {
    data object NotLoaded : GangState
    /** WDGWars answered 404: no gang. */
    data object NoGang : GangState
    data class Loaded(val team: TeamProfileWire.Team) : GangState
}

internal object GangCardText {
    /** "2 146 695", like the profile card; unknown (negative) is "--". */
    fun grouped(value: Long): String =
        if (value < 0) "--" else String.format(java.util.Locale.ROOT, "%,d", value).replace(',', ' ')

    /** Gang colour from #RRGGBB; cyan when WDGWars gives none. */
    fun color(hex: String): Long =
        if (Regex("^#[0-9A-Fa-f]{6}$").matches(hex)) 0xFF000000L or hex.substring(1).toLong(16) else 0xFF00EAF5L

    /** Gang name size: shrink long names so they stay on one line. */
    fun nameSp(name: String): Int = when {
        name.length <= 16 -> 24
        name.length <= 24 -> 19
        name.length <= 32 -> 15
        else -> 12
    }
}

private val CardBackground = Color(0xFF0A141B)
private val CardGrid = Color(0x1424C8D8)
private val CardFrame = Color(0xFF1F4752)
private val BluetoothPink = Color(0xFFFF3E9E)

/**
 * Compact gang card in the style of the WDGWars profile card: at least the
 * card's 2.4:1 size so the swap does not jump, and taller rather than clipped.
 */
@Composable
internal fun GangCard(state: GangState, modifier: Modifier = Modifier) {
    val shape = RoundedCornerShape(14.dp)
    val team = (state as? GangState.Loaded)?.team
    val accent = Color(team?.let { GangCardText.color(it.color) } ?: 0xFF00EAF5L)
    // At least the profile card's height (2.4:1), taller if the text needs it: never clipped.
    BoxWithConstraints(modifier) {
        val minHeight = maxWidth / 2.4f
        Box(Modifier.fillMaxWidth().heightIn(min = minHeight)
            .clip(shape).background(CardBackground).border(1.dp, CardFrame, shape)) {
            // Faint grid, a soft gang-colour glow, and corner brackets, as on the profile card.
            Canvas(Modifier.matchParentSize()) {
                val step = 18.dp.toPx()
                var x = 0f
                while (x < size.width) { drawLine(CardGrid, Offset(x, 0f), Offset(x, size.height), 1f); x += step }
                var y = 0f
                while (y < size.height) { drawLine(CardGrid, Offset(0f, y), Offset(size.width, y), 1f); y += step }
                drawRect(Brush.radialGradient(listOf(accent.copy(alpha = 0.16f), Color.Transparent),
                    center = Offset(size.width * 0.85f, size.height * 0.3f), radius = size.height))
                val inset = 10.dp.toPx()
                val arm = 12.dp.toPx()
                val w = 1.5.dp.toPx()
                val c = CardFrame.copy(alpha = 1f)
                listOf(Offset(inset, inset) to Offset(1f, 1f), Offset(size.width - inset, inset) to Offset(-1f, 1f),
                    Offset(inset, size.height - inset) to Offset(1f, -1f),
                    Offset(size.width - inset, size.height - inset) to Offset(-1f, -1f)).forEach { (p, d) ->
                    drawLine(c, p, Offset(p.x + d.x * arm, p.y), w)
                    drawLine(c, p, Offset(p.x, p.y + d.y * arm), w)
                }
            }
            Column(Modifier.fillMaxWidth().heightIn(min = minHeight)
                .padding(horizontal = 18.dp, vertical = 12.dp),
                verticalArrangement = Arrangement.SpaceBetween) {
                Text("W D G W A R S  •  G A N G", color = HudMuted, fontFamily = FontFamily.Monospace, fontSize = 8.sp)
                when (state) {
                    GangState.NotLoaded -> CardMessage("GANG // NOT LOADED YET", HudMuted)
                    GangState.NoGang -> CardMessage("NO GANG FOUND", HudYellow)
                    is GangState.Loaded -> LoadedGang(state.team, accent)
                }
            }
        }
    }
}

@Composable
private fun CardMessage(text: String, color: Color) {
    Box(Modifier.fillMaxWidth().padding(vertical = 24.dp), contentAlignment = Alignment.Center) {
        Text(text, color = color, fontFamily = FontFamily.Monospace, fontWeight = FontWeight.Bold, fontSize = 14.sp)
    }
}

@Composable
private fun androidx.compose.foundation.layout.ColumnScope.LoadedGang(team: TeamProfileWire.Team, accent: Color) {
    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.Top) {
        Column(Modifier.weight(1f)) {
            Spacer(Modifier.height(2.dp))
            Text(team.name, color = accent, fontWeight = FontWeight.Black,
                fontSize = GangCardText.nameSp(team.name).sp, maxLines = 1, softWrap = false,
                overflow = TextOverflow.Ellipsis)
            Spacer(Modifier.height(2.dp))
            Text("${team.members.size} MEMBERS",
                color = HudMuted, fontFamily = FontFamily.Monospace, fontSize = 8.sp, letterSpacing = 1.sp)
        }
        Spacer(Modifier.width(8.dp))
        RankRing(team.rank, accent)
    }
    Spacer(Modifier.height(10.dp))
    // Gang stats only (the watch GANG screen's figures), no member names.
    Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
        Stat("WI-FI", team.wifi, HudCyan)
        Stat("BLUETOOTH", team.ble, BluetoothPink)
        Stat("TOTAL", team.total, HudText)
        Stat("CREDITS", team.credits, HudGreen)
    }
}

@Composable
private fun Stat(label: String, value: Long, color: Color) {
    Column {
        Text(label, color = HudMuted, fontFamily = FontFamily.Monospace, fontSize = 7.sp, letterSpacing = 1.5.sp)
        Text(GangCardText.grouped(value), color = color, fontFamily = FontFamily.Monospace,
            fontWeight = FontWeight.Bold, fontSize = 13.sp)
    }
}

@Composable
private fun RankRing(rank: Int, accent: Color) {
    Column(horizontalAlignment = Alignment.CenterHorizontally) {
        Box(Modifier.size(42.dp), contentAlignment = Alignment.Center) {
            Canvas(Modifier.fillMaxSize()) {
                val stroke = 4.dp.toPx()
                drawCircle(accent, radius = size.minDimension / 2f - stroke / 2f, style = Stroke(stroke))
            }
            Text(if (rank < 0) "--" else "#$rank", color = HudText, fontFamily = FontFamily.Monospace,
                fontWeight = FontWeight.Bold, fontSize = 13.sp)
        }
    }
}
