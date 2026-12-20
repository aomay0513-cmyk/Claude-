// Cau noi JNI: Kotlin <-> engine Claude (claude.cpp bien dich o che do DLL)
#define CLAUDE_DLL
#include "claude.cpp"
#include <jni.h>

static std::string js(JNIEnv* env, jstring s) {
    const char* c = env->GetStringUTFChars(s, nullptr);
    std::string r = c ? c : "";
    if (c) env->ReleaseStringUTFChars(s, c);
    return r;
}

extern "C" {
JNIEXPORT void JNICALL Java_com_claude_chess_Native_initEngine(JNIEnv*, jclass) { claude_init(); }
JNIEXPORT void JNICALL Java_com_claude_chess_Native_setElo(JNIEnv*, jclass, jint elo) { claude_set_elo(elo); }
JNIEXPORT void JNICALL Java_com_claude_chess_Native_newGame(JNIEnv*, jclass) { claude_new_game(); }
JNIEXPORT jboolean JNICALL Java_com_claude_chess_Native_setPosition(JNIEnv* env, jclass, jstring fen, jstring moves) {
    return claude_set_position(js(env, fen).c_str(), js(env, moves).c_str()) ? JNI_TRUE : JNI_FALSE;
}
JNIEXPORT jstring JNICALL Java_com_claude_chess_Native_bestMove(JNIEnv* env, jclass, jint ms, jint depth) {
    char buf[16] = {0};
    if (!claude_best_move(ms, depth, buf, sizeof(buf))) buf[0] = 0;
    return env->NewStringUTF(buf);
}
JNIEXPORT jboolean JNICALL Java_com_claude_chess_Native_makeMove(JNIEnv* env, jclass, jstring m) {
    return claude_make_move(js(env, m).c_str()) ? JNI_TRUE : JNI_FALSE;
}
JNIEXPORT jboolean JNICALL Java_com_claude_chess_Native_undo(JNIEnv*, jclass) { return claude_undo() ? JNI_TRUE : JNI_FALSE; }
JNIEXPORT jstring JNICALL Java_com_claude_chess_Native_legalMoves(JNIEnv* env, jclass) {
    char buf[4096] = {0}; claude_legal_moves(buf, sizeof(buf)); return env->NewStringUTF(buf);
}
JNIEXPORT jint JNICALL Java_com_claude_chess_Native_status(JNIEnv*, jclass) { return claude_status(); }
JNIEXPORT jstring JNICALL Java_com_claude_chess_Native_fen(JNIEnv* env, jclass) {
    char buf[256] = {0}; claude_fen(buf, sizeof(buf)); return env->NewStringUTF(buf);
}
JNIEXPORT jboolean JNICALL Java_com_claude_chess_Native_inCheck(JNIEnv*, jclass) { return claude_in_check() ? JNI_TRUE : JNI_FALSE; }
JNIEXPORT void JNICALL Java_com_claude_chess_Native_stop(JNIEnv*, jclass) { claude_stop(); }
}
