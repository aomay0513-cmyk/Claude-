package com.claude.chess

import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.asCoroutineDispatcher
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.util.concurrent.Executors

/** Trang thai van co. Moi lenh goi engine chay tuan tu tren 1 luong rieng. */
class Game(private val scope: CoroutineScope) {
    private val worker = Executors.newSingleThreadExecutor().asCoroutineDispatcher()
    private var generation = 0

    /** 64 o, chi so = hang*8 + cot, hang 0 la hang 8 (phia quan Den). ' ' = o trong. */
    var squares by mutableStateOf(List(64) { ' ' })
    var whiteToMove by mutableStateOf(true)
    var legal by mutableStateOf(emptyList<String>())
    var selected by mutableStateOf(-1)
    var lastMove by mutableStateOf("")
    var status by mutableStateOf(0)
    var inCheck by mutableStateOf(false)
    var thinking by mutableStateOf(false)

    var humanWhite by mutableStateOf(true)
    var elo by mutableStateOf(1500f)
    var fullStrength by mutableStateOf(false)
    var thinkMs by mutableStateOf(800f)

    companion object {
        fun name(idx: Int): String = "${'a' + idx % 8}${'8' - idx / 8}"
        fun isWhitePiece(c: Char) = c in "PNBRQK"
        fun isBlackPiece(c: Char) = c in "pnbrqk"
    }

    init { scope.launch(worker) { Native.initEngine() }; newGame() }

    private fun parseFen(fen: String): Pair<List<Char>, Boolean> {
        val parts = fen.split(" ")
        val out = ArrayList<Char>(64)
        for (ch in parts[0]) {
            when {
                ch == '/' -> {}
                ch.isDigit() -> repeat(ch - '0') { out.add(' ') }
                else -> out.add(ch)
            }
        }
        return out to (parts.getOrNull(1) != "b")
    }

    private suspend fun refresh() {
        data class Snap(val fen: String, val legal: List<String>, val status: Int, val check: Boolean)
        val s = withContext(worker) {
            Snap(Native.fen(), Native.legalMoves().split(" ").filter { it.isNotEmpty() }, Native.status(), Native.inCheck())
        }
        val (sq, white) = parseFen(s.fen)
        if (sq.size == 64) squares = sq
        whiteToMove = white; legal = s.legal; status = s.status; inCheck = s.check
    }

    fun newGame() {
        generation++
        Native.stop()
        thinking = false
        scope.launch {
            withContext(worker) {
                Native.setElo(if (fullStrength) 0 else elo.toInt())
                Native.newGame()
            }
            lastMove = ""; selected = -1
            refresh()
            engineMoveIfNeeded()
        }
    }

    fun switchSide() { humanWhite = !humanWhite; newGame() }

    fun undo() {
        if (thinking) return
        scope.launch {
            withContext(worker) {
                Native.undo()
                if (Native.fen().contains(" w ") != humanWhite) Native.undo()
            }
            lastMove = ""; selected = -1
            refresh()
            engineMoveIfNeeded()
        }
    }

    fun onTap(idx: Int) {
        if (thinking || status != 0 || whiteToMove != humanWhite) return
        if (selected >= 0) {
            val prefix = name(selected) + name(idx)
            val moves = legal.filter { it.startsWith(prefix) }
            if (moves.isNotEmpty()) {
                val mv = moves.firstOrNull { it.length == 5 && it[4] == 'q' } ?: moves[0] // tu dong phong Hau
                play(mv); return
            }
        }
        val c = squares[idx]
        val mine = if (humanWhite) isWhitePiece(c) else isBlackPiece(c)
        selected = if (mine && legal.any { it.startsWith(name(idx)) }) idx else -1
    }

    private fun play(mv: String) {
        scope.launch {
            withContext(worker) { Native.makeMove(mv) }
            lastMove = mv; selected = -1
            refresh()
            engineMoveIfNeeded()
        }
    }

    private suspend fun engineMoveIfNeeded() {
        if (status != 0 || whiteToMove == humanWhite) return
        val gen = generation
        thinking = true
        val mv = withContext(worker) {
            if (gen != generation) "" else {
                val b = Native.bestMove(thinkMs.toInt(), 0)
                if (b.isNotEmpty()) Native.makeMove(b)
                b
            }
        }
        if (gen != generation) return
        if (mv.isNotEmpty()) lastMove = mv
        thinking = false
        refresh()
    }
}
