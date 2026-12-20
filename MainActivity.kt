package com.claude.chess

import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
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
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.Checkbox
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Slider
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Shadow
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp

class MainActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContent { MaterialTheme { Screen() } }
    }
}

private val LIGHT = Color(0xFFF0D9B5)
private val DARK = Color(0xFFB58863)
private val SELECTED = Color(0xFFF6F669)
private val LAST = Color(0xFFCDD26A)
private val GLYPH = mapOf('k' to "♚", 'q' to "♛", 'r' to "♜", 'b' to "♝", 'n' to "♞", 'p' to "♟")

@Composable
fun Screen() {
    val scope = rememberCoroutineScope()
    val game = remember { Game(scope) }

    Column(
        Modifier.fillMaxSize().statusBarsPadding().verticalScroll(rememberScrollState()).padding(12.dp),
        verticalArrangement = Arrangement.spacedBy(10.dp)
    ) {
        Text("Claude Chess", fontSize = 22.sp, fontWeight = FontWeight.Bold)
        Text(statusText(game), fontSize = 16.sp)
        Board(game)

        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            Button(onClick = { game.newGame() }) { Text("Ván mới") }
            Button(onClick = { game.undo() }) { Text("Đi lại") }
            Button(onClick = { game.switchSide() }) { Text(if (game.humanWhite) "Chơi Đen" else "Chơi Trắng") }
        }

        Row(verticalAlignment = Alignment.CenterVertically) {
            Checkbox(checked = game.fullStrength, onCheckedChange = { game.fullStrength = it })
            Text("Full sức mạnh (không giới hạn Elo)")
        }
        if (!game.fullStrength) {
            Text("Elo: ${game.elo.toInt()}  (áp dụng từ ván mới)")
            Slider(value = game.elo, onValueChange = { game.elo = it }, valueRange = 800f..2100f, steps = 25)
        }
        Text("Thời gian nghĩ: ${"%.1f".format(game.thinkMs / 1000f)} giây/nước")
        Slider(value = game.thinkMs, onValueChange = { game.thinkMs = it }, valueRange = 200f..5000f)
        Spacer(Modifier.height(24.dp))
    }
}

private fun statusText(g: Game): String = when {
    g.thinking -> "Claude đang nghĩ..."
    g.status == 1 -> "Chiếu hết! " + if (g.whiteToMove) "Đen thắng" else "Trắng thắng"
    g.status == 2 -> "Hòa (hết nước đi)"
    g.status == 3 -> "Hòa"
    else -> (if (g.whiteToMove) "Lượt Trắng" else "Lượt Đen") + (if (g.inCheck) " - đang bị chiếu!" else "") +
        (if (g.whiteToMove == g.humanWhite) " (bạn)" else " (Claude)")
}

@Composable
fun Board(game: Game) {
    val targets = if (game.selected >= 0) {
        val from = Game.name(game.selected)
        game.legal.filter { it.startsWith(from) }.map { it.substring(2, 4) }.toSet()
    } else emptySet()
    val last = game.lastMove

    Column(Modifier.fillMaxWidth()) {
        for (row in 0 until 8) {
            Row(Modifier.fillMaxWidth()) {
                for (col in 0 until 8) {
                    val disp = row * 8 + col
                    val idx = if (game.humanWhite) disp else 63 - disp      // lat ban khi choi Den
                    val file = idx % 8
                    val rank = idx / 8
                    val base = if ((file + rank) % 2 == 0) LIGHT else DARK
                    val nm = Game.name(idx)
                    val bg = when {
                        idx == game.selected -> SELECTED
                        last.length >= 4 && (nm == last.substring(0, 2) || nm == last.substring(2, 4)) -> LAST
                        else -> base
                    }
                    val piece = game.squares[idx]
                    Box(
                        Modifier.weight(1f).aspectRatio(1f).background(bg).clickable { game.onTap(idx) },
                        contentAlignment = Alignment.Center
                    ) {
                        if (piece != ' ') {
                            val white = Game.isWhitePiece(piece)
                            Text(
                                (GLYPH[piece.lowercaseChar()] ?: "?") + "\uFE0E",
                                fontSize = 34.sp,
                                color = if (white) Color.White else Color(0xFF111111),
                                style = TextStyle(shadow = if (white) Shadow(Color.Black, blurRadius = 6f) else null)
                            )
                        }
                        if (nm in targets) {
                            Text("●", fontSize = 16.sp, color = Color(0x88006400))
                        }
                    }
                }
            }
        }
    }
}
