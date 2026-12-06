package com.example.wdghud

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.example.wdghud.PhoneHudMirror.PhoneState
import com.example.wdghud.PhoneHudMirror.WatchState

// Presentation only: the rules live in PhoneHudMirror.

@Composable
internal fun PhoneHudGrid(tiles: List<PhoneHudMirror.Tile>) {
    Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
        tiles.chunked(3).forEach { row ->
            Row(horizontalArrangement = Arrangement.spacedBy(6.dp), modifier = Modifier.fillMaxWidth()) {
                row.forEach { tile -> PhoneHudTile(tile, Modifier.weight(1f)) }
            }
        }
    }
}

@Composable
private fun PhoneHudTile(tile: PhoneHudMirror.Tile, modifier: Modifier) {
    val frame = when (tile.watch) {
        WatchState.ON_WATCH -> HudGreen
        WatchState.SENDING -> HudYellow
        WatchState.NOT_ON_WATCH -> HudRed
        WatchState.NO_DATA -> HudMuted
    }
    Box(
        modifier = modifier
            .aspectRatio(1.1f)
            .border(if (tile.center) 2.dp else 1.dp, frame, RoundedCornerShape(4.dp))
            .background(HudPanelBackground, RoundedCornerShape(4.dp))
            .padding(4.dp)
    ) {
        Column(
            modifier = Modifier.fillMaxSize(),
            horizontalAlignment = Alignment.CenterHorizontally,
            verticalArrangement = Arrangement.SpaceBetween
        ) {
            Text(
                if (tile.center) "YOU" else " ",
                color = HudCyan, fontFamily = FontFamily.Monospace, fontSize = 9.sp
            )
            Text(
                tile.total?.toString() ?: "?",
                color = if (tile.total == null) HudYellow else HudText,
                fontFamily = FontFamily.Monospace,
                fontWeight = FontWeight.Bold,
                fontSize = 20.sp,
                textAlign = TextAlign.Center
            )
            Text(
                when (tile.phone) {
                    PhoneState.MISSING -> "NOT ON PHONE"
                    PhoneState.STALE -> "OLD ${PhoneHudMirror.ageLabel(tile.ageMs ?: 0L)}"
                    PhoneState.FRESH -> "${PhoneHudMirror.ageLabel(tile.ageMs ?: 0L)} AGO"
                },
                color = when (tile.phone) {
                    PhoneState.MISSING -> HudYellow
                    PhoneState.STALE -> HudYellow
                    PhoneState.FRESH -> HudMuted
                },
                fontFamily = FontFamily.Monospace, fontSize = 9.sp
            )
            Text(
                if (tile.fetching) "↓ FETCHING" else when (tile.watch) {
                    WatchState.ON_WATCH -> "ON WATCH"
                    WatchState.SENDING -> "SENDING"
                    WatchState.NOT_ON_WATCH -> "NOT ON WATCH"
                    WatchState.NO_DATA -> "NO DATA"
                },
                color = if (tile.fetching) HudCyan else frame,
                fontFamily = FontFamily.Monospace, fontSize = 9.sp, fontWeight = FontWeight.Bold
            )
        }
    }
}

@Composable
internal fun PhoneHudLegend() {
    Text(
        "FRAME: GREEN on watch · YELLOW sending · RED phone has it, watch doesn't · GREY no data yet",
        color = HudMuted, fontFamily = FontFamily.Monospace, fontSize = 9.sp, lineHeight = 13.sp
    )
    Spacer(Modifier.height(2.dp))
}
