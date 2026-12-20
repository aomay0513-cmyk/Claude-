// ============================================================================
//  Claude Chess Engine 1.0  -  UCI engine (exe cho Cutechess) + DLL (C API)
//  Build exe : g++ -O3 -std=c++17 -static -o claude.exe claude.cpp
//  Build dll : g++ -O3 -std=c++17 -shared -static -DCLAUDE_DLL -o claude.dll claude.cpp
//  Board 0x88, alpha-beta/PVS, TT, null-move, LMR, quiescence, gioi han Elo.
// ============================================================================
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <sstream>
#include <iostream>
#include <algorithm>
#include <chrono>
#include <thread>
#include <atomic>
#include <mutex>

#if defined(_WIN32) && defined(CLAUDE_DLL)
#define API extern "C" __declspec(dllexport)
#else
#define API extern "C"
#endif

typedef uint64_t U64;
enum { P = 1, N, B, R, Q, K };
#define TYPE(p) ((p) & 7)
#define COLOR(p) ((p) >> 3)
#define MK(t, c) ((t) | ((c) << 3))
static const int INF = 32000, MATE = 30000, MAXPLY = 96;
static const int VAL[7] = {0, 100, 320, 330, 500, 900, 0};
static const char* VERSION_STR = "Claude 1.0";
static const char* START_FEN = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";

// ---------------------------------------------------------------- zobrist
static U64 Z[16][128], ZS, ZC[16], ZE[9];
static U64 rngState = 0x9E3779B97F4A7C15ULL;
static U64 rnd() { rngState ^= rngState << 13; rngState ^= rngState >> 7; rngState ^= rngState << 17; return rngState; }
static int CM[128];

// ---------------------------------------------------------------- position
struct Undo { int move, cap, castle, ep, half; U64 key; };
struct Pos {
    int b[128];
    int side, castle, ep, half;
    int ksq[2];
    U64 key;
    std::vector<Undo> st;
};
static const int DN[8] = {33, 31, 18, 14, -33, -31, -18, -14};
static const int DK[8] = {1, -1, 16, -16, 15, 17, -15, -17};
static const int DB[4] = {15, 17, -15, -17};
static const int DR[4] = {1, -1, 16, -16};

static void initEngine() {
    static bool done = false;
    if (done) return;
    done = true;
    for (int i = 0; i < 16; i++) for (int j = 0; j < 128; j++) Z[i][j] = rnd();
    ZS = rnd();
    for (int i = 0; i < 16; i++) ZC[i] = rnd();
    for (int i = 0; i < 9; i++) ZE[i] = rnd();
    for (int i = 0; i < 128; i++) CM[i] = 15;
    CM[0] = 13; CM[4] = 12; CM[7] = 14; CM[112] = 7; CM[116] = 3; CM[119] = 11;
}

static U64 computeKey(const Pos& p) {
    U64 k = 0;
    for (int s = 0; s < 128; s++) { if (s & 0x88) continue; if (p.b[s]) k ^= Z[p.b[s]][s]; }
    if (p.side) k ^= ZS;
    k ^= ZC[p.castle];
    if (p.ep >= 0) k ^= ZE[p.ep & 7];
    return k;
}

static bool attacked(const Pos& p, int sq, int by) {
    int s;
    if (by == 0) {
        s = sq - 15; if (!(s & 0x88) && p.b[s] == MK(P, 0)) return true;
        s = sq - 17; if (!(s & 0x88) && p.b[s] == MK(P, 0)) return true;
    } else {
        s = sq + 15; if (!(s & 0x88) && p.b[s] == MK(P, 1)) return true;
        s = sq + 17; if (!(s & 0x88) && p.b[s] == MK(P, 1)) return true;
    }
    for (int i = 0; i < 8; i++) { s = sq + DN[i]; if (!(s & 0x88) && p.b[s] == MK(N, by)) return true; }
    for (int i = 0; i < 8; i++) { s = sq + DK[i]; if (!(s & 0x88) && p.b[s] == MK(K, by)) return true; }
    for (int i = 0; i < 4; i++) {
        int d = DB[i]; s = sq + d;
        while (!(s & 0x88)) {
            int pc = p.b[s];
            if (pc) { if (COLOR(pc) == by && (TYPE(pc) == B || TYPE(pc) == Q)) return true; break; }
            s += d;
        }
    }
    for (int i = 0; i < 4; i++) {
        int d = DR[i]; s = sq + d;
        while (!(s & 0x88)) {
            int pc = p.b[s];
            if (pc) { if (COLOR(pc) == by && (TYPE(pc) == R || TYPE(pc) == Q)) return true; break; }
            s += d;
        }
    }
    return false;
}

struct ML { int m[256]; int s[256]; int n; };
static inline void addMove(ML& l, int from, int to, int promo, int fl) {
    l.m[l.n++] = from | (to << 8) | (promo << 16) | (fl << 20);
}

static void gen(const Pos& p, ML& l, bool caps) {
    l.n = 0;
    int us = p.side, them = us ^ 1, dir = us == 0 ? 16 : -16;
    for (int r = 0; r < 8; r++) for (int f = 0; f < 8; f++) {
        int sq = r * 16 + f, pc = p.b[sq];
        if (!pc || COLOR(pc) != us) continue;
        int t = TYPE(pc);
        if (t == P) {
            int promoR = us == 0 ? 6 : 1, startR = us == 0 ? 1 : 6;
            int to = sq + dir;
            if (!p.b[to]) {
                if (r == promoR) { for (int pr = Q; pr >= N; pr--) addMove(l, sq, to, pr, 0); }
                else if (!caps) {
                    addMove(l, sq, to, 0, 0);
                    if (r == startR && !p.b[to + dir]) addMove(l, sq, to + dir, 0, 4);
                }
            }
            for (int d = -1; d <= 1; d += 2) {
                int c = sq + dir + d;
                if (c & 0x88) continue;
                if (p.b[c] && COLOR(p.b[c]) != us) {
                    if (r == promoR) { for (int pr = Q; pr >= N; pr--) addMove(l, sq, c, pr, 0); }
                    else addMove(l, sq, c, 0, 0);
                } else if (c == p.ep) addMove(l, sq, c, 0, 1);
            }
        } else if (t == N || t == K) {
            const int* D = t == N ? DN : DK;
            for (int i = 0; i < 8; i++) {
                int to = sq + D[i];
                if (to & 0x88) continue;
                int c = p.b[to];
                if (c) { if (COLOR(c) != us) addMove(l, sq, to, 0, 0); }
                else if (!caps) addMove(l, sq, to, 0, 0);
            }
            if (t == K && !caps) {
                int base = us * 0x70;
                if ((p.castle & (us == 0 ? 1 : 4)) && !p.b[base + 5] && !p.b[base + 6] &&
                    !attacked(p, base + 4, them) && !attacked(p, base + 5, them))
                    addMove(l, base + 4, base + 6, 0, 2);
                if ((p.castle & (us == 0 ? 2 : 8)) && !p.b[base + 1] && !p.b[base + 2] && !p.b[base + 3] &&
                    !attacked(p, base + 4, them) && !attacked(p, base + 3, them))
                    addMove(l, base + 4, base + 2, 0, 2);
            }
        } else {
            const int* D; int nd;
            // bishop: 4 diag, rook: 4 orth, queen: both
            for (int pass = 0; pass < 2; pass++) {
                if (pass == 0) { if (t == R) continue; D = DB; nd = 4; }
                else { if (t == B) continue; D = DR; nd = 4; }
                for (int i = 0; i < nd; i++) {
                    int d = D[i], to = sq + d;
                    while (!(to & 0x88)) {
                        int c = p.b[to];
                        if (c) { if (COLOR(c) != us) addMove(l, sq, to, 0, 0); break; }
                        if (!caps) addMove(l, sq, to, 0, 0);
                        to += d;
                    }
                }
            }
        }
    }
}

static void unmake(Pos& p) {
    Undo u = p.st.back(); p.st.pop_back();
    p.side ^= 1; int us = p.side;
    p.key = u.key; p.castle = u.castle; p.ep = u.ep; p.half = u.half;
    int m = u.move;
    if (!m) return;
    int from = m & 255, to = (m >> 8) & 255, promo = (m >> 16) & 15, fl = (m >> 20) & 15;
    int dir = us == 0 ? 16 : -16;
    int pc = promo ? MK(P, us) : p.b[to];
    p.b[from] = pc; p.b[to] = 0;
    if (fl & 1) p.b[to - dir] = u.cap; else p.b[to] = u.cap;
    if (fl & 2) {
        int rf, rt;
        if (to > from) { rf = from + 3; rt = from + 1; } else { rf = from - 4; rt = from - 1; }
        p.b[rf] = p.b[rt]; p.b[rt] = 0;
    }
    if (TYPE(pc) == K) p.ksq[us] = from;
}

static bool make(Pos& p, int m) {
    int from = m & 255, to = (m >> 8) & 255, promo = (m >> 16) & 15, fl = (m >> 20) & 15;
    int us = p.side, dir = us == 0 ? 16 : -16;
    int pc = p.b[from];
    int cap = (fl & 1) ? p.b[to - dir] : p.b[to];
    p.st.push_back({m, cap, p.castle, p.ep, p.half, p.key});
    U64 k = p.key;
    if (p.ep >= 0) k ^= ZE[p.ep & 7];
    p.ep = -1;
    k ^= ZC[p.castle];
    p.half++;
    if (cap || TYPE(pc) == P) p.half = 0;
    if (cap) { int cs = (fl & 1) ? to - dir : to; k ^= Z[cap][cs]; p.b[cs] = 0; }
    k ^= Z[pc][from]; p.b[from] = 0;
    int np = promo ? MK(promo, us) : pc;
    p.b[to] = np; k ^= Z[np][to];
    if (fl & 2) {
        int rf, rt;
        if (to > from) { rf = from + 3; rt = from + 1; } else { rf = from - 4; rt = from - 1; }
        int rk = p.b[rf]; p.b[rf] = 0; p.b[rt] = rk;
        k ^= Z[rk][rf] ^ Z[rk][rt];
    }
    if (TYPE(pc) == K) p.ksq[us] = to;
    if (fl & 4) { p.ep = from + dir; k ^= ZE[p.ep & 7]; }
    p.castle &= CM[from] & CM[to];
    k ^= ZC[p.castle];
    p.side ^= 1; k ^= ZS;
    p.key = k;
    if (attacked(p, p.ksq[us], us ^ 1)) { unmake(p); return false; }
    return true;
}

static void makeNull(Pos& p) {
    p.st.push_back({0, 0, p.castle, p.ep, p.half, p.key});
    if (p.ep >= 0) p.key ^= ZE[p.ep & 7];
    p.ep = -1; p.side ^= 1; p.key ^= ZS; p.half++;
}

static bool isRep(const Pos& p) {
    int n = (int)p.st.size();
    for (int i = 2; i <= p.half && i <= n; i += 2) if (p.st[n - i].key == p.key) return true;
    return false;
}

static bool hasPieces(const Pos& p, int side) {
    for (int s = 0; s < 128; s++) {
        if (s & 0x88) { s += 7; continue; }
        int pc = p.b[s];
        if (pc && COLOR(pc) == side && TYPE(pc) >= N && TYPE(pc) <= Q) return true;
    }
    return false;
}

static std::string mstr(int m) {
    int from = m & 255, to = (m >> 8) & 255, pr = (m >> 16) & 15;
    std::string s;
    s += char('a' + (from & 7)); s += char('1' + (from >> 4));
    s += char('a' + (to & 7));   s += char('1' + (to >> 4));
    if (pr) s += " pnbrqk"[pr];
    return s;
}

static void setFen(Pos& p, const std::string& fen) {
    memset(p.b, 0, sizeof(p.b));
    p.st.clear();
    std::istringstream is(fen);
    std::string bd, sd, ca, ep; int hm = 0, fm = 1;
    is >> bd >> sd >> ca >> ep >> hm >> fm;
    int r = 7, f = 0;
    for (char c : bd) {
        if (c == '/') { r--; f = 0; }
        else if (c >= '1' && c <= '8') f += c - '0';
        else {
            const char* pcs = "PNBRQK";
            const char* q = strchr(pcs, toupper(c));
            if (q) {
                int t = int(q - pcs) + 1, col = isupper(c) ? 0 : 1;
                int sq = r * 16 + f;
                p.b[sq] = MK(t, col);
                if (t == K) p.ksq[col] = sq;
            }
            f++;
        }
    }
    p.side = (sd == "b") ? 1 : 0;
    p.castle = 0;
    for (char c : ca) { if (c == 'K') p.castle |= 1; if (c == 'Q') p.castle |= 2; if (c == 'k') p.castle |= 4; if (c == 'q') p.castle |= 8; }
    p.ep = -1;
    if (ep.size() == 2 && ep[0] >= 'a' && ep[0] <= 'h') p.ep = (ep[1] - '1') * 16 + (ep[0] - 'a');
    p.half = hm;
    p.key = computeKey(p);
}

static bool findMove(Pos& p, const std::string& s, int& out) {
    ML l; gen(p, l, false);
    for (int i = 0; i < l.n; i++) {
        if (mstr(l.m[i]) == s) {
            if (make(p, l.m[i])) { out = l.m[i]; return true; }
        }
    }
    return false;
}

static U64 perft(Pos& p, int d) {
    if (d == 0) return 1;
    ML l; gen(p, l, false);
    U64 n = 0;
    for (int i = 0; i < l.n; i++) {
        if (!make(p, l.m[i])) continue;
        n += perft(p, d - 1);
        unmake(p);
    }
    return n;
}

// ---------------------------------------------------------------- evaluation
static int noiseAmp = 0;

static int evalPos(const Pos& p) {
    int mg = 0, eg = 0, ph = 0, bishops[2] = {0, 0}, minors = 0, majors = 0, pawns = 0;
    for (int r = 0; r < 8; r++) for (int f = 0; f < 8; f++) {
        int sq = r * 16 + f, pc = p.b[sq];
        if (!pc) continue;
        int c = COLOR(pc), t = TYPE(pc);
        int rr = c == 0 ? r : 7 - r;
        int dc = (abs(2 * f - 7) + abs(2 * r - 7)) / 2;
        int m = VAL[t], e = VAL[t];
        switch (t) {
            case P: pawns++; m += rr * 5 + ((f == 3 || f == 4) ? 6 : 0) - ((f == 0 || f == 7) ? 5 : 0); e += rr * rr * 2 + rr * 3; break;
            case N: ph += 1; minors++; m += -5 * dc - (rr == 0 ? 10 : 0); e += -4 * dc; break;
            case B: ph += 1; minors++; bishops[c]++; m += -2 * dc - (rr == 0 ? 8 : 0); e += -2 * dc; break;
            case R: ph += 2; majors++; m += (rr == 6 ? 12 : 0) + ((f == 3 || f == 4) ? 4 : 0); e += (rr == 6 ? 10 : 0); break;
            case Q: ph += 4; majors++; m += -dc; e += -dc; break;
            case K: m += -rr * 20 + ((f <= 2 || f >= 6) ? 12 : 0); e += -(dc - 1) * 8; break;
        }
        if (c == 0) { mg += m; eg += e; } else { mg -= m; eg -= e; }
    }
    if (!pawns && !majors && minors <= 1) return 0;
    int ph2 = std::min(ph, 24);
    int sc = (mg * ph2 + eg * (24 - ph2)) / 24;
    if (bishops[0] >= 2) sc += 25;
    if (bishops[1] >= 2) sc -= 25;
    if (p.side) sc = -sc;
    sc += 8;
    if (noiseAmp) sc += (int)(((p.key * 0x9E3779B97F4A7C15ULL) >> 33) % (2 * noiseAmp + 1)) - noiseAmp;
    return sc;
}

// ---------------------------------------------------------------- search
struct TTE { U64 key; int move; int16_t score; int8_t depth; uint8_t flag; };
static std::vector<TTE> TT;
static U64 ttMask = 0;
static void ttResize(int mb) {
    size_t n = 1;
    while ((n * 2) * sizeof(TTE) <= (size_t)mb * 1024 * 1024) n *= 2;
    TT.assign(n, TTE{0, 0, 0, 0, 0});
    ttMask = n - 1;
}

static std::atomic<bool> stopFlag(false);
static U64 nodes = 0, nodeLimit = 0;
static std::chrono::steady_clock::time_point startT;
static int64_t softMs = 0, hardMs = 0;
static int killers[MAXPLY + 2][2];
static int history[2][128][128];
static int pvTable[MAXPLY + 2][MAXPLY + 2], pvLen[MAXPLY + 2];

static bool limitStrength = true;
static int uciElo = 2100;
static int moveOverhead = 30;
static int hashMB = 64;

static int64_t elapsedMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - startT).count();
}
static inline void checkStop() {
    if (stopFlag) return;
    if (nodeLimit && nodes >= nodeLimit) { stopFlag = true; return; }
    if (hardMs > 0 && elapsedMs() >= hardMs) stopFlag = true;
}

static void scoreMoves(const Pos& p, ML& l, int ttm, int ply) {
    for (int i = 0; i < l.n; i++) {
        int m = l.m[i], from = m & 255, to = (m >> 8) & 255, promo = (m >> 16) & 15, fl = (m >> 20) & 15;
        int s;
        if (m == ttm) s = 10000000;
        else {
            int cap = p.b[to];
            if (cap || (fl & 1)) {
                int ct = (fl & 1) ? P : TYPE(cap);
                s = 1000000 + VAL[ct] * 10 - VAL[TYPE(p.b[from])] / 10;
            } else if (promo) s = 950000 + VAL[promo];
            else if (m == killers[ply][0]) s = 900000;
            else if (m == killers[ply][1]) s = 800000;
            else s = std::min(history[p.side][from][to], 700000);
            if ((cap || (fl & 1)) && promo) s += VAL[promo];
        }
        l.s[i] = s;
    }
}
static inline void pick(ML& l, int i) {
    int bi = i;
    for (int j = i + 1; j < l.n; j++) if (l.s[j] > l.s[bi]) bi = j;
    if (bi != i) { std::swap(l.m[i], l.m[bi]); std::swap(l.s[i], l.s[bi]); }
}

static int quiesce(Pos& p, int alpha, int beta, int ply) {
    nodes++;
    if (!(nodes & 2047)) checkStop();
    if (stopFlag) return 0;
    if (ply >= MAXPLY - 1) return evalPos(p);
    bool inCheck = attacked(p, p.ksq[p.side], p.side ^ 1);
    int stand = -INF;
    if (!inCheck) {
        stand = evalPos(p);
        if (stand >= beta) return stand;
        if (stand > alpha) alpha = stand;
    }
    ML l; gen(p, l, !inCheck);
    scoreMoves(p, l, 0, ply);
    int best = stand, legal = 0;
    for (int i = 0; i < l.n; i++) {
        pick(l, i);
        int m = l.m[i], to = (m >> 8) & 255, promo = (m >> 16) & 15, fl = (m >> 20) & 15;
        if (!inCheck && !promo) {
            int cv = (fl & 1) ? 100 : VAL[TYPE(p.b[to])];
            if (stand + cv + 200 < alpha) continue;
        }
        if (!make(p, m)) continue;
        legal++;
        int s = -quiesce(p, -beta, -alpha, ply + 1);
        unmake(p);
        if (stopFlag) return 0;
        if (s > best) { best = s; if (s > alpha) { alpha = s; if (s >= beta) return s; } }
    }
    if (inCheck && !legal) return -MATE + ply;
    return best;
}

static int negamax(Pos& p, int depth, int alpha, int beta, int ply, bool allowNull) {
    pvLen[ply] = ply;
    bool pvNode = beta - alpha > 1;
    if (ply > 0) {
        if (stopFlag) return 0;
        if (isRep(p) || p.half >= 100) return 0;
        if (ply >= MAXPLY - 1) return evalPos(p);
    }
    bool inCheck = attacked(p, p.ksq[p.side], p.side ^ 1);
    if (inCheck) depth++;
    if (depth <= 0) return quiesce(p, alpha, beta, ply);
    nodes++;
    if (!(nodes & 2047)) checkStop();
    if (stopFlag) return 0;

    TTE& e = TT[p.key & ttMask];
    int ttMove = 0;
    if (e.key == p.key) {
        ttMove = e.move;
        if (!pvNode && ply > 0 && e.depth >= depth) {
            int s = e.score;
            if (s >= MATE - 200) s -= ply; else if (s <= -MATE + 200) s += ply;
            if (e.flag == 1) return s;
            if (e.flag == 2 && s >= beta) return s;
            if (e.flag == 3 && s <= alpha) return s;
        }
    }

    int se = inCheck ? -INF : evalPos(p);
    if (!pvNode && !inCheck && depth <= 3 && se - 120 * depth >= beta && std::abs(beta) < MATE - 200) return se - 120 * depth;
    if (allowNull && !pvNode && !inCheck && depth >= 3 && se >= beta && hasPieces(p, p.side)) {
        int Rd = 2 + depth / 4;
        makeNull(p);
        int s = -negamax(p, depth - 1 - Rd, -beta, -beta + 1, ply + 1, false);
        unmake(p);
        if (stopFlag) return 0;
        if (s >= beta) return s >= MATE - 200 ? beta : s;
    }

    ML l; gen(p, l, false);
    scoreMoves(p, l, ttMove, ply);
    int best = -INF, bestMove = 0, legal = 0, origAlpha = alpha;
    for (int i = 0; i < l.n; i++) {
        pick(l, i);
        int m = l.m[i], from = m & 255, to = (m >> 8) & 255, promo = (m >> 16) & 15, fl = (m >> 20) & 15;
        bool isCap = p.b[to] || (fl & 1);
        bool quiet = !isCap && !promo;
        int us = p.side;
        if (!make(p, m)) continue;
        legal++;
        bool givesCheck = attacked(p, p.ksq[p.side], p.side ^ 1);
        int newDepth = depth - 1, s;
        if (legal == 1) s = -negamax(p, newDepth, -beta, -alpha, ply + 1, true);
        else {
            int red = 0;
            if (depth >= 3 && legal > 3 && quiet && !inCheck && !givesCheck) red = 1 + (legal > 8) + (depth > 6);
            s = -negamax(p, newDepth - red, -alpha - 1, -alpha, ply + 1, true);
            if (s > alpha && red) s = -negamax(p, newDepth, -alpha - 1, -alpha, ply + 1, true);
            if (s > alpha && s < beta) s = -negamax(p, newDepth, -beta, -alpha, ply + 1, true);
        }
        unmake(p);
        if (stopFlag) return 0;
        if (s > best) {
            best = s; bestMove = m;
            if (s > alpha) {
                alpha = s;
                pvTable[ply][ply] = m;
                for (int j = ply + 1; j < pvLen[ply + 1]; j++) pvTable[ply][j] = pvTable[ply + 1][j];
                pvLen[ply] = std::max(pvLen[ply + 1], ply + 1);
                if (s >= beta) {
                    if (quiet) {
                        if (killers[ply][0] != m) { killers[ply][1] = killers[ply][0]; killers[ply][0] = m; }
                        history[us][from][to] += depth * depth;
                    }
                    break;
                }
            }
        }
    }
    if (!legal) return inCheck ? -MATE + ply : 0;
    int flag = best >= beta ? 2 : (best > origAlpha ? 1 : 3);
    int sc = best;
    if (sc >= MATE - 200) sc += ply; else if (sc <= -MATE + 200) sc -= ply;
    TTE& w = TT[p.key & ttMask];
    w.key = p.key; w.move = bestMove; w.score = (int16_t)sc; w.depth = (int8_t)std::min(depth, 120); w.flag = (uint8_t)flag;
    return best;
}

struct Limits {
    int64_t movetime = 0, wtime = -1, btime = -1, winc = 0, binc = 0;
    int movestogo = 0, depth = 0; U64 nodes = 0; bool infinite = false;
};
static std::mutex outMx;
static void say(const std::string& s) {
    std::lock_guard<std::mutex> g(outMx);
    fputs(s.c_str(), stdout); fputc('\n', stdout); fflush(stdout);
}

// Tim nuoc di tot nhat. Tra ve 0 neu het nuoc di.
static int searchBest(Pos& p, const Limits& lim, bool print) {
    startT = std::chrono::steady_clock::now();
    nodes = 0; nodeLimit = lim.nodes;
    memset(killers, 0, sizeof(killers));
    memset(history, 0, sizeof(history));
    memset(pvTable, 0, sizeof(pvTable));
    softMs = hardMs = 0;
    if (lim.movetime > 0) { softMs = hardMs = std::max<int64_t>(1, lim.movetime - moveOverhead); }
    else if (!lim.infinite && !lim.depth && !lim.nodes) {
        int64_t t = p.side == 0 ? lim.wtime : lim.btime, inc = p.side == 0 ? lim.winc : lim.binc;
        if (t >= 0) {
            int mtg = lim.movestogo > 0 ? std::min(lim.movestogo, 50) : 30;
            double base = (double)t / mtg + inc * 0.75;
            if (base > t * 0.5) base = t * 0.5;
            double hard = std::min(base * 3.0, t * 0.6);
            hard = std::min(hard, (double)(t - moveOverhead - 20));
            if (hard < 1) hard = 1;
            hardMs = (int64_t)hard; softMs = (int64_t)std::min(base, hard);
            if (softMs < 1) softMs = 1;
        }
    }
    int maxD = lim.depth > 0 ? std::min(lim.depth, MAXPLY - 2) : MAXPLY - 2;
    noiseAmp = 0;
    if (limitStrength) {
        int cap = 1 + (std::max(800, std::min(2100, uciElo)) - 800) * 11 / 1300;
        maxD = std::min(maxD, cap);
        noiseAmp = (2100 - std::max(800, std::min(2100, uciElo))) / 6;
    }
    ML root; gen(p, root, false);
    int bestMove = 0, legalCount = 0;
    for (int i = 0; i < root.n; i++) {
        if (make(p, root.m[i])) { unmake(p); legalCount++; if (!bestMove) bestMove = root.m[i]; }
    }
    if (!bestMove) return 0;
    bool timed = softMs > 0 && !lim.infinite;
    if (legalCount == 1 && timed) return bestMove;
    int lastScore = 0;
    for (int d = 1; d <= maxD; d++) {
        int s = negamax(p, d, -INF, INF, 0, true);
        if (stopFlag && d > 1) break;
        if (stopFlag) break;
        lastScore = s;
        if (pvLen[0] > 0 && pvTable[0][0]) bestMove = pvTable[0][0];
        if (print) {
            int64_t ms = elapsedMs();
            std::string sc;
            if (std::abs(s) >= MATE - 200) { int mt = (MATE - std::abs(s) + 1) / 2; sc = "mate " + std::to_string(s > 0 ? mt : -mt); }
            else sc = "cp " + std::to_string(s);
            std::string pv;
            for (int i = 0; i < pvLen[0]; i++) pv += " " + mstr(pvTable[0][i]);
            say("info depth " + std::to_string(d) + " score " + sc + " nodes " + std::to_string(nodes) +
                " nps " + std::to_string(ms > 0 ? nodes * 1000 / ms : nodes) + " time " + std::to_string(ms) + " pv" + pv);
        }
        if (timed && elapsedMs() > softMs * 6 / 10) break;
        if (!lim.infinite && std::abs(lastScore) >= MATE - 200 && d >= 4 && !lim.depth) break;
    }
    return bestMove;
}

static void resetState() {
    if (TT.empty()) ttResize(hashMB);
    else for (auto& t : TT) t = TTE{0, 0, 0, 0, 0};
    memset(killers, 0, sizeof(killers));
    memset(history, 0, sizeof(history));
}

// ---------------------------------------------------------------- DLL API
#ifdef CLAUDE_DLL
static Pos dllPos;
static bool dllInit = false;
API const char* claude_version() { return VERSION_STR; }
API void claude_init() {
    initEngine(); ttResize(hashMB); setFen(dllPos, START_FEN); dllInit = true;
}
// elo <= 0 : khong gioi han suc manh; 800..2100 : gioi han
API void claude_set_elo(int elo) { if (elo <= 0) limitStrength = false; else { limitStrength = true; uciElo = elo; } }
API void claude_set_hash(int mb) { hashMB = mb < 1 ? 1 : mb; ttResize(hashMB); }
API void claude_new_game() { if (!dllInit) claude_init(); resetState(); setFen(dllPos, START_FEN); }
// fen: "startpos" hoac chuoi FEN. moves: "e2e4 e7e5 ..." (co the NULL)
API int claude_set_position(const char* fen, const char* moves) {
    if (!dllInit) claude_init();
    std::string f = fen ? fen : "startpos";
    setFen(dllPos, f == "startpos" ? START_FEN : f);
    if (moves) {
        std::istringstream is(moves); std::string t; int m;
        while (is >> t) if (!findMove(dllPos, t, m)) return 0;
    }
    return 1;
}
// Tra ve 1 neu co nuoc di (ghi vao out, vd "e2e4"), 0 neu het nuoc.
API int claude_best_move(int movetime_ms, int depth, char* out, int outlen) {
    if (!dllInit) claude_init();
    Limits lim; lim.movetime = movetime_ms > 0 ? movetime_ms + moveOverhead : 0; lim.depth = depth;
    if (!lim.movetime && !lim.depth) lim.movetime = 1000;
    stopFlag = false;
    Pos copy = dllPos;
    int m = searchBest(copy, lim, false);
    if (!m) return 0;
    std::string s = mstr(m);
    snprintf(out, outlen, "%s", s.c_str());
    return 1;
}

static std::string fenOf(const Pos& p) {
    std::string s;
    for (int r = 7; r >= 0; r--) {
        int e = 0;
        for (int f = 0; f < 8; f++) {
            int pc = p.b[r * 16 + f];
            if (!pc) { e++; continue; }
            if (e) { s += char('0' + e); e = 0; }
            char c = "PNBRQK"[TYPE(pc) - 1];
            s += COLOR(pc) ? char(c + 32) : c;
        }
        if (e) s += char('0' + e);
        if (r) s += '/';
    }
    s += p.side ? " b " : " w ";
    std::string c;
    if (p.castle & 1) { c += 'K'; }
    if (p.castle & 2) { c += 'Q'; }
    if (p.castle & 4) { c += 'k'; }
    if (p.castle & 8) { c += 'q'; }
    s += c.empty() ? "-" : c;
    s += " ";
    if (p.ep >= 0) { s += char('a' + (p.ep & 7)); s += char('1' + (p.ep >> 4)); } else s += "-";
    s += " " + std::to_string(p.half) + " 1";
    return s;
}
API int claude_fen(char* out, int outlen) { if (!dllInit) claude_init(); snprintf(out, outlen, "%s", fenOf(dllPos).c_str()); return 1; }
API int claude_make_move(const char* uci) { if (!dllInit) claude_init(); int m; return findMove(dllPos, uci ? uci : "", m) ? 1 : 0; }
API int claude_undo() { if (dllPos.st.empty()) return 0; unmake(dllPos); return 1; }
API int claude_legal_moves(char* out, int outlen) {
    if (!dllInit) claude_init();
    ML l; gen(dllPos, l, false);
    std::string s;
    for (int i = 0; i < l.n; i++) if (make(dllPos, l.m[i])) { unmake(dllPos); s += (s.empty() ? "" : " ") + mstr(l.m[i]); }
    snprintf(out, outlen, "%s", s.c_str());
    return 1;
}
API int claude_in_check() { if (!dllInit) claude_init(); return attacked(dllPos, dllPos.ksq[dllPos.side], dllPos.side ^ 1) ? 1 : 0; }
// 0 dang choi, 1 chieu het (ben dang toi luot thua), 2 pat, 3 hoa (50 nuoc / lap / thieu quan)
API int claude_status() {
    if (!dllInit) claude_init();
    ML l; gen(dllPos, l, false);
    int legal = 0;
    for (int i = 0; i < l.n; i++) if (make(dllPos, l.m[i])) { unmake(dllPos); legal++; }
    if (!legal) return claude_in_check() ? 1 : 2;
    if (dllPos.half >= 100 || isRep(dllPos)) return 3;
    int pawns = 0, majors = 0, minors = 0;
    for (int s2 = 0; s2 < 128; s2++) {
        if (s2 & 0x88) { s2 += 7; continue; }
        int t = TYPE(dllPos.b[s2]);
        if (t == P) pawns++; else if (t == R || t == Q) majors++; else if (t == N || t == B) minors++;
    }
    if (!pawns && !majors && minors <= 1) return 3;
    return 0;
}
API void claude_stop() { stopFlag = true; }
#else
// ---------------------------------------------------------------- UCI (exe)
static std::thread th;
static void stopSearch() { stopFlag = true; if (th.joinable()) th.join(); }

int main() {
    initEngine();
    ttResize(hashMB);
    Pos pos; setFen(pos, START_FEN);
    std::string line;
    while (std::getline(std::cin, line)) {
        std::istringstream is(line);
        std::string cmd; is >> cmd;
        if (cmd == "uci") {
            say(std::string("id name ") + VERSION_STR);
            say("id author Claude (Anthropic)");
            say("option name Hash type spin default 64 min 1 max 4096");
            say("option name Move Overhead type spin default 30 min 0 max 5000");
            say("option name UCI_LimitStrength type check default true");
            say("option name UCI_Elo type spin default 2100 min 800 max 2100");
            say("uciok");
        } else if (cmd == "isready") {
            say("readyok");
        } else if (cmd == "setoption") {
            std::string tok, name, value; bool inVal = false;
            while (is >> tok) {
                if (tok == "name" && !inVal && name.empty()) continue;
                if (tok == "value" && !inVal) { inVal = true; continue; }
                if (inVal) value += (value.empty() ? "" : " ") + tok;
                else name += (name.empty() ? "" : " ") + tok;
            }
            stopSearch();
            if (name == "Hash") { hashMB = std::max(1, std::atoi(value.c_str())); ttResize(hashMB); }
            else if (name == "Move Overhead") moveOverhead = std::max(0, std::atoi(value.c_str()));
            else if (name == "UCI_LimitStrength") limitStrength = (value == "true");
            else if (name == "UCI_Elo") uciElo = std::atoi(value.c_str());
        } else if (cmd == "ucinewgame") {
            stopSearch(); resetState(); setFen(pos, START_FEN);
        } else if (cmd == "position") {
            stopSearch();
            std::string tok; is >> tok;
            if (tok == "startpos") { setFen(pos, START_FEN); is >> tok; }
            else if (tok == "fen") {
                std::string fen;
                while (is >> tok && tok != "moves") fen += tok + " ";
                setFen(pos, fen);
            }
            if (tok == "moves") {
                while (is >> tok) { int m; if (!findMove(pos, tok, m)) break; }
            }
        } else if (cmd == "go") {
            stopSearch();
            Limits lim; std::string tok;
            while (is >> tok) {
                if (tok == "wtime") is >> lim.wtime;
                else if (tok == "btime") is >> lim.btime;
                else if (tok == "winc") is >> lim.winc;
                else if (tok == "binc") is >> lim.binc;
                else if (tok == "movestogo") is >> lim.movestogo;
                else if (tok == "movetime") is >> lim.movetime;
                else if (tok == "depth") is >> lim.depth;
                else if (tok == "nodes") is >> lim.nodes;
                else if (tok == "infinite") lim.infinite = true;
            }
            stopFlag = false;
            Pos copy = pos;
            th = std::thread([copy, lim]() mutable {
                int m = searchBest(copy, lim, true);
                if (lim.infinite) while (!stopFlag) std::this_thread::sleep_for(std::chrono::milliseconds(5));
                say(m ? "bestmove " + mstr(m) : "bestmove 0000");
            });
        } else if (cmd == "stop") {
            stopSearch();
        } else if (cmd == "perft") {
            int d = 1; is >> d;
            auto t0 = std::chrono::steady_clock::now();
            U64 n = perft(pos, d);
            auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
            say("perft " + std::to_string(d) + " = " + std::to_string(n) + " (" + std::to_string(ms) + " ms)");
        } else if (cmd == "quit") {
            break;
        }
    }
    stopSearch();
    return 0;
}
#endif
