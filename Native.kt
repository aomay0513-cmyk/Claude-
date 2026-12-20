package com.claude.chess

/** Cau noi toi libclaude.so (engine Claude, C++). Chi goi tu 1 luong duy nhat (xem Game). */
object Native {
    init { System.loadLibrary("claude") }

    @JvmStatic external fun initEngine()
    @JvmStatic external fun setElo(elo: Int)          // 0 = full suc manh, 800..2100 = gioi han
    @JvmStatic external fun newGame()
    @JvmStatic external fun setPosition(fen: String, moves: String): Boolean
    @JvmStatic external fun bestMove(ms: Int, depth: Int): String
    @JvmStatic external fun makeMove(uci: String): Boolean
    @JvmStatic external fun undo(): Boolean
    @JvmStatic external fun legalMoves(): String
    @JvmStatic external fun status(): Int             // 0 choi, 1 chieu het, 2 pat, 3 hoa
    @JvmStatic external fun fen(): String
    @JvmStatic external fun inCheck(): Boolean
    @JvmStatic external fun stop()
}
