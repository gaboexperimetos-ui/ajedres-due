#include "chess.h"
#include <string.h>
#include <stdlib.h>
#include "bb_tables.h"
#include "bb_ahead.h"

#ifndef CHESS_NO_BOOK
#include "book_data.h"
#endif

static const int VAL[7] = {0, 100, 320, 330, 500, 900, 20000};
static const int MATE = 100000;
static const int INF = 1000000;

// Tablas a8..h1 (perspectiva blanca). El indice se espeja para negras.
static const int16_t PST[6][64] = {
  { 0, 0, 0, 0, 0, 0, 0, 0,
   50,50,50,50,50,50,50,50,
   10,10,20,30,30,20,10,10,
    5, 5,10,25,25,10, 5, 5,
    0, 0, 0,20,20, 0, 0, 0,
    5,-5,-10,0, 0,-10,-5, 5,
    5,10,10,-20,-20,10,10,5,
    0, 0, 0, 0, 0, 0, 0, 0 },
  {-50,-40,-30,-30,-30,-30,-40,-50,
   -40,-20,  0,  0,  0,  0,-20,-40,
   -30,  0, 10, 15, 15, 10,  0,-30,
   -30,  5, 15, 20, 20, 15,  5,-30,
   -30,  0, 15, 20, 20, 15,  0,-30,
   -30,  5, 10, 15, 15, 10,  5,-30,
   -40,-20,  0,  5,  5,  0,-20,-40,
   -50,-40,-30,-30,-30,-30,-40,-50 },
  {-20,-10,-10,-10,-10,-10,-10,-20,
   -10,  0,  0,  0,  0,  0,  0,-10,
   -10,  0,  5, 10, 10,  5,  0,-10,
   -10,  5,  5, 10, 10,  5,  5,-10,
   -10,  0, 10, 10, 10, 10,  0,-10,
   -10, 10, 10, 10, 10, 10, 10,-10,
   -10,  5,  0,  0,  0,  0,  5,-10,
   -20,-10,-10,-10,-10,-10,-10,-20 },
  {  0,  0,  0,  0,  0,  0,  0,  0,
     5, 10, 10, 10, 10, 10, 10,  5,
    -5,  0,  0,  0,  0,  0,  0, -5,
    -5,  0,  0,  0,  0,  0,  0, -5,
    -5,  0,  0,  0,  0,  0,  0, -5,
    -5,  0,  0,  0,  0,  0,  0, -5,
    -5,  0,  0,  0,  0,  0,  0, -5,
     0,  0,  0,  5,  5,  0,  0,  0 },
  {-20,-10,-10, -5, -5,-10,-10,-20,
   -10,  0,  0,  0,  0,  0,  0,-10,
   -10,  0,  5,  5,  5,  5,  0,-10,
    -5,  0,  5,  5,  5,  5,  0, -5,
     0,  0,  5,  5,  5,  5,  0, -5,
   -10,  5,  5,  5,  5,  5,  0,-10,
   -10,  0,  5,  0,  0,  0,  0,-10,
   -20,-10,-10, -5, -5,-10,-10,-20 },
  {-30,-40,-40,-50,-50,-40,-40,-30,
   -30,-40,-40,-50,-50,-40,-40,-30,
   -30,-40,-40,-50,-50,-40,-40,-30,
   -30,-40,-40,-50,-50,-40,-40,-30,
   -20,-30,-30,-40,-40,-30,-30,-20,
   -10,-20,-20,-20,-20,-20,-20,-10,
    20, 20,  0,  0,  0,  0, 20, 20,
    20, 30, 10,  0,  0, 10, 30, 20 }
};

static const int16_t KING_END[64] = {
  -50,-40,-30,-20,-20,-30,-40,-50,
  -30,-20,-10,  0,  0,-10,-20,-30,
  -30,-10, 20, 30, 30, 20,-10,-30,
  -30,-10, 30, 40, 40, 30,-10,-30,
  -30,-10, 30, 40, 40, 30,-10,-30,
  -30,-10, 20, 30, 30, 20,-10,-30,
  -30,-30,  0,  0,  0,  0,-30,-30,
  -50,-30,-30,-30,-30,-30,-30,-50
};

static int16_t EVAL_PIECE[16][64];

static void eval_init() {
  for (int p = 0; p < 16; p++) {
    int t = p & 7, c = (p & 8) ? 1 : 0;
    for (int sq = 0; sq < 64; sq++) {
      int v = 0;
      if (t >= PAWN && t < KING) {
        int r = sq >> 3, f = sq & 7;
        int idx = c == 0 ? (7 - r) * 8 + f : r * 8 + f;
        v = VAL[t] + PST[t - 1][idx];
        if (c) v = -v;
      }
      EVAL_PIECE[p][sq] = (int16_t)v;
    }
  }
}

static int8_t board[128];
static uint64_t bb_piece[2][6];
static uint64_t bb_occ[2];
static inline int bb_idx(int sq) { return ((sq >> 1) & 0x38) | (sq & 7); }
static inline void bb_put(int sq, int8_t p) {
  if (!p) return;
  uint64_t bit = 1ULL << bb_idx(sq);
  int c = (p & 8) ? 1 : 0, t = (p & 7) - 1;
  bb_piece[c][t] |= bit;
  bb_occ[c] |= bit;
}
static inline void bb_take(int sq, int8_t p) {
  if (!p) return;
  uint64_t bit = 1ULL << bb_idx(sq);
  int c = (p & 8) ? 1 : 0, t = (p & 7) - 1;
  bb_piece[c][t] &= ~bit;
  bb_occ[c] &= ~bit;
}
static void bb_rebuild() {
  memset(bb_piece, 0, sizeof(bb_piece));
  memset(bb_occ, 0, sizeof(bb_occ));
  for (int r = 0; r < 8; r++)
    for (int f = 0; f < 8; f++) {
      int sq = (r << 4) | f;
      if (board[sq]) bb_put(sq, board[sq]);
    }
}
static int turn;
static int ep;
static int castle;
static int halfmove;
static int king_pos[2];
static int undo_sp;

struct Undo {
  Move m;
  int8_t captured;
  int8_t captured_sq;
  uint8_t castle;
  int8_t ep;
  int halfmove;
  uint64_t hash;
};
static Undo undo_stack[256];

static unsigned long deadline;
static bool stop_search;
static long nodes;
static Move root_best;
static int last_depth;
static int last_score;

static uint64_t zpiece[12][128];
static uint64_t zcastle[16];
static uint64_t zep[128];
static uint64_t zside;
static uint64_t pos_key;

static uint32_t killer[64][2];
static uint8_t history[2][4096];
static uint32_t root_hint;
static int16_t move_scores[256];

static inline bool on_board(int sq) { return (sq & 0x88) == 0; }
static inline int color_of(int8_t p) { return (p & 8) ? 1 : 0; }
static inline int type_of(int8_t p) { return p & 7; }
static inline int8_t pc(int color, int type) { return (int8_t)(type | (color ? 8 : 0)); }

static inline void zhash_piece(uint64_t &k, int8_t p, int sq) {
  if (p) k ^= zpiece[color_of(p) * 6 + (type_of(p) - 1)][sq];
}

static inline int comp_sq(int sq) { return (sq >> 4) * 8 + (sq & 7); }
static inline int hist_index(Move m) { return comp_sq(m.from) * 64 + comp_sq(m.to); }

static inline uint32_t pack_move(Move m) {
  return (uint32_t)m.from | ((uint32_t)m.to << 7) | ((uint32_t)m.promo << 14);
}
static inline Move unpack_move(uint32_t v) {
  Move m; m.from = v & 127; m.to = (v >> 7) & 127; m.promo = (v >> 14) & 7; return m;
}

static int evaluate() {
  int score = 0;
  int npm = 0;
  static const int PASSED[8] = {0, 10, 25, 45, 70, 110, 160, 0};
  uint64_t pawns[2] = {bb_piece[0][PAWN - 1], bb_piece[1][PAWN - 1]};
  uint8_t fm[2];
  int extra = 0;
  for (int c = 0; c < 2; c++) {
    uint64_t x = pawns[c] | (pawns[c] >> 32);
    x |= x >> 16;
    x |= x >> 8;
    fm[c] = (uint8_t)x;
  }
  for (int c = 0; c < 2; c++) {
    uint64_t p = pawns[c];
    uint8_t m = fm[c];
    int doubled = (__builtin_popcountll(p) - __builtin_popcount((unsigned)m)) * 15;
    int iso = __builtin_popcount((unsigned)(m & ~(((unsigned)m << 1) | ((unsigned)m >> 1)) & 0xFF)) * 12;
    extra += c == 0 ? -(doubled + iso) : (doubled + iso);
    uint64_t enemy = pawns[c ^ 1];
    uint64_t occ = p;
    int8_t base = c ? 8 : 0;
    while (occ) {
      int idx = __builtin_ctzll(occ);
      occ &= occ - 1;
      score += EVAL_PIECE[base + PAWN][idx];
      if (!(enemy & PAWN_AHEAD_H[c][idx])) {
        int rel = c == 0 ? (idx >> 3) : 7 - (idx >> 3);
        if (rel >= 1 && rel <= 6) {
          int bonus = PASSED[rel];
          extra += c == 0 ? bonus : -bonus;
        }
      }
    }
    int bishops = 0;
    for (int t = KNIGHT; t <= QUEEN; t++) {
      occ = bb_piece[c][t - 1];
      if (!occ) continue;
      int validx = VAL[t];
      int8_t pt = base + t;
      while (occ) {
        int idx = __builtin_ctzll(occ);
        occ &= occ - 1;
        score += EVAL_PIECE[pt][idx];
        npm += validx;
        if (t == BISHOP) bishops++;
        else if (t == ROOK) {
          int f = idx & 7;
          if (!((fm[c] >> f) & 1)) {
            int bonus = ((fm[c ^ 1] >> f) & 1) ? 8 : 16;
            extra += c == 0 ? bonus : -bonus;
          }
          int rr = idx >> 3;
          int rel_rank = c == 0 ? rr : 7 - rr;
          if (rel_rank == 6) extra += c == 0 ? 15 : -15;
        }
      }
    }
    if (bishops >= 2) extra += c == 0 ? 35 : -35;
  }
  bool endgame = npm <= 2000;
  for (int c = 0; c < 2; c++) {
    int sq = king_pos[c];
    int idx = c == 0 ? (7 - (sq >> 4)) * 8 + (sq & 7) : (sq >> 4) * 8 + (sq & 7);
    int v = endgame ? KING_END[idx] : PST[5][idx];
    score += c == 0 ? v : -v;
  }
  if (!endgame) {
    for (int c = 0; c < 2; c++) {
      int kf = king_pos[c] & 7, kr = king_pos[c] >> 4;
      int dir = c == 0 ? 1 : -1;
      int missing = 0;
      for (int f = (kf > 0 ? kf - 1 : 0); f <= (kf < 7 ? kf + 1 : 7); f++) {
        bool ok = false;
        for (int step = 1; step <= 2 && !ok; step++) {
          int r = kr + dir * step;
          if (r >= 0 && r <= 7 && board[r * 16 + f] == pc(c, PAWN)) ok = true;
        }
        if (!ok) missing++;
      }
      int pen = missing * 12;
      extra += c == 0 ? -pen : pen;
    }
  }
  return score + extra;
}

static bool attacked(int sq, int by) {
  int s = bb_idx(sq);
  if (bb_piece[by][PAWN - 1] & PAWN_FROM[by][s]) return true;
  if (bb_piece[by][KNIGHT - 1] & ATT_KNIGHT[s]) return true;
  if (bb_piece[by][KING - 1] & ATT_KING[s]) return true;
  uint64_t occ = bb_occ[0] | bb_occ[1];
  uint64_t rq = bb_piece[by][ROOK - 1] | bb_piece[by][QUEEN - 1];
  if (rq) {
    uint64_t b = RAY_MASK[s][0] & occ;
    if (b) { uint64_t f = b & (~b + 1); if (f & rq) return true; }
    b = RAY_MASK[s][1] & occ;
    if (b) { uint64_t f = 1ULL << (63 - __builtin_clzll(b)); if (f & rq) return true; }
    b = RAY_MASK[s][2] & occ;
    if (b) { uint64_t f = b & (~b + 1); if (f & rq) return true; }
    b = RAY_MASK[s][3] & occ;
    if (b) { uint64_t f = 1ULL << (63 - __builtin_clzll(b)); if (f & rq) return true; }
  }
  uint64_t bq = bb_piece[by][BISHOP - 1] | bb_piece[by][QUEEN - 1];
  if (bq) {
    uint64_t b = RAY_MASK[s][4] & occ;
    if (b) { uint64_t f = b & (~b + 1); if (f & bq) return true; }
    b = RAY_MASK[s][5] & occ;
    if (b) { uint64_t f = b & (~b + 1); if (f & bq) return true; }
    b = RAY_MASK[s][6] & occ;
    if (b) { uint64_t f = 1ULL << (63 - __builtin_clzll(b)); if (f & bq) return true; }
    b = RAY_MASK[s][7] & occ;
    if (b) { uint64_t f = 1ULL << (63 - __builtin_clzll(b)); if (f & bq) return true; }
  }
  return false;
}

static void add_move(Move *list, int *n, int from, int to, int promo) {
  list[*n].from = (uint8_t)from;
  list[*n].to = (uint8_t)to;
  list[*n].promo = (uint8_t)promo;
  (*n)++;
}

static void gen_pseudo(Move *list, int *n, bool capturesOnly) {
  *n = 0;
  uint64_t occ = bb_occ[turn];
  while (occ) {
    int idx = __builtin_ctzll(occ);
    occ &= occ - 1;
    int sq = ((idx >> 3) << 4) | (idx & 7);
    int8_t p = board[sq];
    int c = turn;
    int t = type_of(p);
    if (t == PAWN) {
      int dir = c == 0 ? 16 : -16;
      int start = c == 0 ? 1 : 6;
      int promoRank = c == 0 ? 7 : 0;
      int one = sq + dir;
      if (on_board(one) && !board[one]) {
        if ((one >> 4) == promoRank) {
          add_move(list, n, sq, one, QUEEN);
          add_move(list, n, sq, one, ROOK);
          add_move(list, n, sq, one, BISHOP);
          add_move(list, n, sq, one, KNIGHT);
        } else if (!capturesOnly) {
          add_move(list, n, sq, one, 0);
          int two = sq + 2 * dir;
          if ((sq >> 4) == start && on_board(two) && !board[two])
            add_move(list, n, sq, two, 0);
        }
      }
      for (int d = -1; d <= 1; d += 2) {
        int to = sq + dir + d;
        if (!on_board(to)) continue;
        int8_t target = board[to];
        if (target && color_of(target) != c) {
          if ((to >> 4) == promoRank) {
            add_move(list, n, sq, to, QUEEN);
            add_move(list, n, sq, to, ROOK);
            add_move(list, n, sq, to, BISHOP);
            add_move(list, n, sq, to, KNIGHT);
          } else {
            add_move(list, n, sq, to, 0);
          }
        } else if (!target && to == ep) {
          add_move(list, n, sq, to, 0);
        }
      }
    } else if (t == KNIGHT) {
      static const int off[8] = {18, 33, 31, 14, -14, -31, -33, -18};
      for (int i = 0; i < 8; i++) {
        int to = sq + off[i];
        if (!on_board(to)) continue;
        int8_t target = board[to];
        if (!target) { if (!capturesOnly) add_move(list, n, sq, to, 0); }
        else if (color_of(target) != c) add_move(list, n, sq, to, 0);
      }
    } else if (t == KING) {
      static const int off[8] = {1, -1, 16, -16, 15, 17, -15, -17};
      for (int i = 0; i < 8; i++) {
        int to = sq + off[i];
        if (!on_board(to)) continue;
        int8_t target = board[to];
        if (!target) { if (!capturesOnly) add_move(list, n, sq, to, 0); }
        else if (color_of(target) != c) add_move(list, n, sq, to, 0);
      }
      if (!capturesOnly) {
        if (c == 0) {
          if ((castle & 1) && !board[5] && !board[6] && board[7] == ROOK &&
              !attacked(4, 1) && !attacked(5, 1) && !attacked(6, 1))
            add_move(list, n, 4, 6, 0);
          if ((castle & 2) && !board[1] && !board[2] && !board[3] && board[0] == ROOK &&
              !attacked(4, 1) && !attacked(3, 1) && !attacked(2, 1))
            add_move(list, n, 4, 2, 0);
        } else {
          if ((castle & 4) && !board[117] && !board[118] && board[119] == (ROOK | 8) &&
              !attacked(116, 0) && !attacked(117, 0) && !attacked(118, 0))
            add_move(list, n, 116, 118, 0);
          if ((castle & 8) && !board[113] && !board[114] && !board[115] && board[112] == (ROOK | 8) &&
              !attacked(116, 0) && !attacked(115, 0) && !attacked(114, 0))
            add_move(list, n, 116, 114, 0);
        }
      }
    } else {
      static const int rookdir[4] = {1, -1, 16, -16};
      static const int bishopdir[4] = {15, 17, -15, -17};
      if (capturesOnly) {
        static const uint8_t rray[4] = {0, 1, 2, 3};
        static const uint8_t bray[4] = {5, 4, 6, 7};
        uint64_t occ = bb_occ[0] | bb_occ[1];
        uint64_t enemy = bb_occ[c ^ 1];
        int bidx = bb_idx(sq);
        if (t == ROOK || t == QUEEN) {
          for (int i = 0; i < 4; i++) {
            uint64_t b = RAY_MASK[bidx][rray[i]] & occ;
            if (!b) continue;
            int ti = (i == 0 || i == 2) ? __builtin_ctzll(b) : 63 - __builtin_clzll(b);
            if ((enemy >> ti) & 1)
              add_move(list, n, sq, ((ti >> 3) << 4) | (ti & 7), 0);
          }
        }
        if (t == BISHOP || t == QUEEN) {
          for (int i = 0; i < 4; i++) {
            uint64_t b = RAY_MASK[bidx][bray[i]] & occ;
            if (!b) continue;
            int ti = (i < 2) ? __builtin_ctzll(b) : 63 - __builtin_clzll(b);
            if ((enemy >> ti) & 1)
              add_move(list, n, sq, ((ti >> 3) << 4) | (ti & 7), 0);
          }
        }
      } else {
        if (t == ROOK || t == QUEEN) {
          for (int i = 0; i < 4; i++) {
            int d = rookdir[i];
            for (int to = sq + d; on_board(to); to += d) {
              int8_t target = board[to];
              if (!target) add_move(list, n, sq, to, 0);
              else { if (color_of(target) != c) add_move(list, n, sq, to, 0); break; }
            }
          }
        }
        if (t == BISHOP || t == QUEEN) {
          for (int i = 0; i < 4; i++) {
            int d = bishopdir[i];
            for (int to = sq + d; on_board(to); to += d) {
              int8_t target = board[to];
              if (!target) add_move(list, n, sq, to, 0);
              else { if (color_of(target) != c) add_move(list, n, sq, to, 0); break; }
            }
          }
        }
      }
    }
  }
}

static void make_move(Move m) {
  Undo &u = undo_stack[undo_sp++];
  u.m = m;
  u.castle = (uint8_t)castle;
  u.ep = (int8_t)ep;
  u.halfmove = halfmove;
  u.hash = pos_key;
  uint64_t h = pos_key;
  h ^= zcastle[castle & 15];
  if (ep >= 0 && ep < 128) h ^= zep[ep];
  if (turn) h ^= zside;
  int8_t p = board[m.from];
  int c = color_of(p);
  int t = type_of(p);
  u.captured = 0;
  u.captured_sq = (int8_t)m.to;
  int delta = (int)m.to - (int)m.from;
  bool diagonal = delta == 15 || delta == -15 || delta == 17 || delta == -17;
  if (t == PAWN && m.to == ep && !board[m.to] && diagonal) {
    int cap_sq = m.to + (c == 0 ? -16 : 16);
    u.captured = board[cap_sq];
    u.captured_sq = (int8_t)cap_sq;
    board[cap_sq] = 0;
  } else {
    u.captured = board[m.to];
  }
  zhash_piece(h, p, m.from);
  zhash_piece(h, m.promo ? pc(c, m.promo) : p, m.to);
  zhash_piece(h, u.captured, u.captured_sq);
  board[m.from] = 0;
  board[m.to] = m.promo ? pc(c, m.promo) : p;
  bb_take(m.from, p);
  if (u.captured) bb_take(u.captured_sq, u.captured);
  bb_put(m.to, m.promo ? pc(c, m.promo) : p);
  if (t == KING) {
    king_pos[c] = m.to;
    castle &= c == 0 ? ~3 : ~12;
    if (delta == 2) {
      int rf = c == 0 ? 7 : 119, rt = c == 0 ? 5 : 117;
      board[rt] = board[rf]; board[rf] = 0;
      bb_take(rf, pc(c, ROOK)); bb_put(rt, pc(c, ROOK));
      zhash_piece(h, pc(c, ROOK), rf);
      zhash_piece(h, pc(c, ROOK), rt);
    } else if (delta == -2) {
      int rf = c == 0 ? 0 : 112, rt = c == 0 ? 3 : 115;
      board[rt] = board[rf]; board[rf] = 0;
      bb_take(rf, pc(c, ROOK)); bb_put(rt, pc(c, ROOK));
      zhash_piece(h, pc(c, ROOK), rf);
      zhash_piece(h, pc(c, ROOK), rt);
    }
  }
  if (t == ROOK) {
    if (c == 0) { if (m.from == 0) castle &= ~2; else if (m.from == 7) castle &= ~1; }
    else { if (m.from == 112) castle &= ~8; else if (m.from == 119) castle &= ~4; }
  }
  if (u.captured && type_of(u.captured) == ROOK) {
    int cs = u.captured_sq;
    if (cs == 0) castle &= ~2; else if (cs == 7) castle &= ~1;
    else if (cs == 112) castle &= ~8; else if (cs == 119) castle &= ~4;
  }
  ep = -1;
  if (t == PAWN && (delta == 32 || delta == -32)) ep = m.from + (c == 0 ? 16 : -16);
  halfmove = (t == PAWN || u.captured) ? 0 : halfmove + 1;
  turn ^= 1;
  h ^= zcastle[castle & 15];
  if (ep >= 0 && ep < 128) h ^= zep[ep];
  if (turn) h ^= zside;
  pos_key = h;
}

static void unmake_move() {
  Undo &u = undo_stack[--undo_sp];
  Move m = u.m;
  int c = turn ^ 1;
  int8_t moved = board[m.to];
  int mt = m.promo ? PAWN : type_of(moved);
  board[m.from] = m.promo ? pc(c, PAWN) : moved;
  board[m.to] = 0;
  if (u.captured_sq != (int8_t)m.to) board[u.captured_sq] = u.captured;
  else board[m.to] = u.captured;
  bb_take(m.to, moved);
  bb_put(m.from, m.promo ? pc(c, PAWN) : moved);
  if (u.captured) bb_put(u.captured_sq, u.captured);
  if (mt == KING) {
    king_pos[c] = m.from;
    int delta = (int)m.to - (int)m.from;
    if (delta == 2) {
      int rf = c == 0 ? 7 : 119, rt = c == 0 ? 5 : 117;
      board[rf] = board[rt]; board[rt] = 0;
      bb_take(rt, pc(c, ROOK)); bb_put(rf, pc(c, ROOK));
    } else if (delta == -2) {
      int rf = c == 0 ? 0 : 112, rt = c == 0 ? 3 : 115;
      board[rf] = board[rt]; board[rt] = 0;
      bb_take(rt, pc(c, ROOK)); bb_put(rf, pc(c, ROOK));
    }
  }
  castle = u.castle;
  ep = u.ep;
  halfmove = u.halfmove;
  turn ^= 1;
  pos_key = u.hash;
}

static uint64_t pinned_pieces(int us) {
  static const int dirs[8] = {15, 17, -15, -17, 1, -1, 16, -16};
  uint64_t pinned = 0;
  int ksq = king_pos[us];
  for (int di = 0; di < 8; di++) {
    int d = dirs[di];
    bool diag = d == 15 || d == 17 || d == -15 || d == -17;
    int first = -1;
    for (int t = ksq + d; on_board(t); t += d) {
      int8_t p = board[t];
      if (!p) continue;
      if (color_of(p) == us) {
        if (first >= 0) break;
        first = t;
      } else {
        if (first >= 0) {
          int pt = type_of(p);
          if (diag ? (pt == BISHOP || pt == QUEEN) : (pt == ROOK || pt == QUEEN))
            pinned |= 1ULL << comp_sq(first);
        }
        break;
      }
    }
  }
  return pinned;
}

static int gen_legal(Move *out, int max) {
  Move tmp[256];
  int n = 0;
  gen_pseudo(tmp, &n, false);
  int k = 0;
  int us = turn, them = us ^ 1;
  bool inCheck = attacked(king_pos[us], them);
  uint64_t pinned = inCheck ? 0 : pinned_pieces(us);
  for (int i = 0; i < n && k < max; i++) {
    Move m = tmp[i];
    int8_t moved = board[m.from];
    int8_t captured = board[m.to];
    int delta = (int)m.to - (int)m.from;
    bool diagonal = delta == 15 || delta == -15 || delta == 17 || delta == -17;
    int cap_sq = m.to;
    bool epcap = type_of(moved) == PAWN && m.to == ep && !captured && diagonal;
    int mt = type_of(moved);
    if (!inCheck && mt != KING && !epcap &&
        !(pinned & (1ULL << comp_sq(m.from)))) {
      out[k++] = m;
      continue;
    }
    if (epcap) {
      cap_sq = m.to + (us == 0 ? -16 : 16);
      captured = board[cap_sq];
      board[cap_sq] = 0;
    }
    int8_t newp = m.promo ? pc(us, m.promo) : moved;
    board[m.from] = 0;
    board[m.to] = newp;
    bb_take(m.from, moved);
    if (captured) bb_take(cap_sq, captured);
    bb_put(m.to, newp);
    if (mt == KING) {
      king_pos[us] = m.to;
      if (delta == 2) {
        int rf = us == 0 ? 7 : 119, rt = us == 0 ? 5 : 117;
        board[rt] = board[rf]; board[rf] = 0;
        bb_take(rf, pc(us, ROOK)); bb_put(rt, pc(us, ROOK));
      } else if (delta == -2) {
        int rf = us == 0 ? 0 : 112, rt = us == 0 ? 3 : 115;
        board[rt] = board[rf]; board[rf] = 0;
        bb_take(rf, pc(us, ROOK)); bb_put(rt, pc(us, ROOK));
      }
    }
    bool legal = !attacked(king_pos[us], them);
    if (mt == KING) {
      king_pos[us] = m.from;
      if (delta == 2) {
        int rf = us == 0 ? 7 : 119, rt = us == 0 ? 5 : 117;
        board[rf] = board[rt]; board[rt] = 0;
        bb_take(rt, pc(us, ROOK)); bb_put(rf, pc(us, ROOK));
      } else if (delta == -2) {
        int rf = us == 0 ? 0 : 112, rt = us == 0 ? 3 : 115;
        board[rf] = board[rt]; board[rt] = 0;
        bb_take(rt, pc(us, ROOK)); bb_put(rf, pc(us, ROOK));
      }
    }
    board[m.to] = 0;
    board[m.from] = moved;
    if (epcap) board[cap_sq] = captured;
    else board[m.to] = captured;
    bb_take(m.to, newp);
    if (captured) bb_put(cap_sq, captured);
    bb_put(m.from, moved);
    if (legal) out[k++] = m;
  }
  return k;
}

static int capture_score(Move m) {
  int8_t victim = board[m.to];
  int s = 0;
  if (m.promo) s += 500 + VAL[m.promo];
  if (victim) s += 1000 + VAL[type_of(victim)] * 8 - VAL[type_of(board[m.from])];
  else if (type_of(board[m.from]) == PAWN && m.to == ep)
    s += 1000 + VAL[PAWN] * 8 - VAL[PAWN];
  return s;
}

static int move_score(Move m, int ply, uint32_t ttm) {
  if (ttm && pack_move(m) == ttm) return 30000;
  int s = capture_score(m);
  if (s) return 20000 + s;
  if (ply >= 0) {
    uint32_t pm = pack_move(m);
    int kp = ply & 63;
    if (killer[kp][0] == pm) return 15000;
    if (killer[kp][1] == pm) return 14900;
    return 1000 + (int)history[turn][hist_index(m)] * 4;
  }
  return 0;
}

static void order_moves(Move *list, int n, int ply, uint32_t ttm) {
  for (int i = 0; i < n; i++) move_scores[i] = (int16_t)move_score(list[i], ply, ttm);
  for (int i = 1; i < n; i++) {
    Move m = list[i];
    int16_t sc = move_scores[i];
    int j = i - 1;
    while (j >= 0 && move_scores[j] < sc) {
      list[j + 1] = list[j];
      move_scores[j + 1] = move_scores[j];
      j--;
    }
    list[j + 1] = m;
    move_scores[j + 1] = sc;
  }
}

static int quiesce(int alpha, int beta, int qply) {
  if ((++nodes & 1023) == 0 && ahora_ms() >= deadline) stop_search = true;
  if (stop_search) return 0;
  if (halfmove >= 100) return 0;
  if (attacked(king_pos[turn], turn ^ 1)) {
    if (qply >= 10) return 0;
    Move list[256];
    int n = gen_legal(list, 256);
    if (n == 0) return -MATE + qply;
    order_moves(list, n, -1, 0);
    int best = -INF;
    for (int i = 0; i < n; i++) {
      make_move(list[i]);
      int score = -quiesce(-beta, -alpha, qply + 1);
      unmake_move();
      if (stop_search) return 0;
      if (score > best) best = score;
      if (score > alpha) alpha = score;
      if (alpha >= beta) break;
    }
    return best;
  }
  int stand = (turn == 0) ? evaluate() : -evaluate();
  if (stand >= beta) return beta;
  if (stand > alpha) alpha = stand;
  if (qply >= 6) return alpha;
  Move list[256];
  int n = 0;
  gen_pseudo(list, &n, true);
  order_moves(list, n, -1, 0);
  for (int i = 0; i < n; i++) {
    Move m = list[i];
    int gain = 0;
    if (board[m.to]) gain = VAL[type_of(board[m.to])];
    else if (type_of(board[m.from]) == PAWN && m.to == ep) gain = VAL[PAWN];
    if (m.promo) gain += VAL[m.promo] - VAL[PAWN];
    if (stand + gain + 200 < alpha) continue;
    make_move(m);
    int mover = turn ^ 1;
    if (attacked(king_pos[mover], turn)) { unmake_move(); continue; }
    int score = -quiesce(-beta, -alpha, qply + 1);
    unmake_move();
    if (stop_search) return 0;
    if (score >= beta) return beta;
    if (score > alpha) alpha = score;
  }
  return alpha;
}

// --- Tabla de transposicion (aprovecha la RAM libre) -----------------------
#define TT_BITS 11
#define TT_SIZE (1 << TT_BITS)
enum { TT_EXACT = 0, TT_LOWER = 1, TT_UPPER = 2 };

struct TTEntry {
  uint64_t key;
  uint32_t move; // from | to<<7 | promo<<14
  int16_t score;
  uint8_t depth;
  uint8_t flag;
};
static TTEntry tt[TT_SIZE];

static bool zinit_done = false;

static uint64_t rng_state = 0x9E3779B97F4A7C15ull;
static uint64_t rnd64() {
  rng_state ^= rng_state << 13; rng_state ^= rng_state >> 7; rng_state ^= rng_state << 17;
  return rng_state;
}

static void zobrist_init() {
  if (zinit_done) return;
  zinit_done = true;
  eval_init();
  for (int i = 0; i < 12; i++)
    for (int s = 0; s < 128; s++) zpiece[i][s] = rnd64();
  for (int i = 0; i < 16; i++) zcastle[i] = rnd64();
  for (int s = 0; s < 128; s++) zep[s] = rnd64();
  zside = rnd64();
  memset(tt, 0, sizeof(tt));
}

static uint64_t zobrist() {
  uint64_t k = 0;
  for (int sq = 0; sq < 128; sq++) {
    int8_t p = board[sq];
    if (!p) continue;
    int idx = color_of(p) * 6 + (type_of(p) - 1);
    k ^= zpiece[idx][sq];
  }
  k ^= zcastle[castle & 15];
  if (ep >= 0 && ep < 128) k ^= zep[ep];
  if (turn) k ^= zside;
  return k;
}

uint64_t chess_hash() {
  zobrist_init();
  return zobrist();
}

static inline uint16_t book_pack(Move m) {
  int f = ((m.from >> 4) << 3) | (m.from & 7);
  int t = ((m.to >> 4) << 3) | (m.to & 7);
  return (uint16_t)(f | (t << 6) | ((m.promo & 7) << 12));
}

static inline Move book_unpack(uint16_t v) {
  Move m;
  int f = v & 63, t = (v >> 6) & 63;
  m.from = (uint8_t)(((f >> 3) << 4) | (f & 7));
  m.to = (uint8_t)(((t >> 3) << 4) | (t & 7));
  m.promo = (uint8_t)((v >> 12) & 7);
  return m;
}

int chess_book_size() {
#ifndef CHESS_NO_BOOK
  return CHESS_BOOK_N;
#else
  return 0;
#endif
}

Move chess_book_move() {
  Move none = {0, 0, 0};
#ifndef CHESS_NO_BOOK
  uint32_t key = (uint32_t)(chess_hash() >> 32);
  Move legal[256];
  int n = gen_legal(legal, 256);
  for (int i = 0; i < CHESS_BOOK_N; i++) {
    if (CHESS_BOOK[i].key != key) continue;
    Move m = book_unpack(CHESS_BOOK[i].move);
    for (int j = 0; j < n; j++) {
      if (legal[j].from == m.from && legal[j].to == m.to && legal[j].promo == m.promo) return legal[j];
    }
  }
#endif
  return none;
}

static bool has_non_pawn_material(int c) {
  for (int r = 0; r < 8; r++)
    for (int f = 0; f < 8; f++) {
      int8_t p = board[(r << 4) | f];
      if (!p || color_of(p) != c) continue;
      int t = type_of(p);
      if (t == KNIGHT || t == BISHOP || t == ROOK || t == QUEEN) return true;
    }
  return false;
}

static bool is_repetition() {
  for (int i = undo_sp - 2; i >= 0 && i >= undo_sp - halfmove; i -= 2)
    if (undo_stack[i].hash == pos_key) return true;
  return false;
}

static int negamax(int depth, int alpha, int beta, int ply) {
  if ((++nodes & 1023) == 0 && ahora_ms() >= deadline) stop_search = true;
  if (stop_search) return 0;
  if (halfmove >= 100) return 0;
  if (depth <= 0) return quiesce(alpha, beta, 0);
  if (ply > 0 && halfmove >= 2 && is_repetition()) return 0;
  bool inCheck = attacked(king_pos[turn], turn ^ 1);
  if (inCheck && depth < 60) depth++;
  uint32_t tmv = 0;
  int a0 = alpha;
  if (ply > 0 && halfmove < 80) {
    TTEntry *c = &tt[pos_key & (TT_SIZE - 1)];
    if (c->key == pos_key) {
      tmv = c->move;
      if (c->depth >= depth) {
        int s = c->score;
        if (s > -15000 && s < 15000) {
          if (c->flag == TT_EXACT) return s;
          if (c->flag == TT_LOWER && s >= beta) return s;
          if (c->flag == TT_UPPER && s <= alpha) return s;
        }
      }
    }
  }
  Move list[256];
  int n = gen_legal(list, 256);
  if (n == 0) return inCheck ? -MATE + ply : 0;

  if (!inCheck && ply > 0 && depth <= 4 && halfmove < 80) {
    int ev = (turn == 0) ? evaluate() : -evaluate();
    if (ev - 90 * depth >= beta) return ev;
  }
  uint32_t order_hint = (ply == 0) ? root_hint : tmv;
  order_moves(list, n, ply, order_hint);

  if (ply > 0 && !inCheck && depth >= 3 && halfmove < 80 && has_non_pawn_material(turn)) {
    int R = depth >= 6 ? 3 : 2;
    uint64_t saved_key = pos_key;
    int saved_ep = ep;
    int saved_half = halfmove;
    pos_key ^= zside;
    if (ep >= 0 && ep < 128) pos_key ^= zep[ep];
    ep = -1;
    turn ^= 1;
    halfmove++;
    int score = -negamax(depth - 1 - R, -beta, -beta + 1, ply + 1);
    turn ^= 1;
    ep = saved_ep;
    halfmove = saved_half;
    pos_key = saved_key;
    if (stop_search) return 0;
    if (score >= beta) return beta;
  }

  int best = -INF;
  Move bestMove = list[0];
  for (int i = 0; i < n; i++) {
    Move m = list[i];
    bool capture = board[m.to] != 0 ||
                   (type_of(board[m.from]) == PAWN && m.to == ep);
    bool quiet = !capture && !m.promo;
    make_move(m);
    int score;
    if (i == 0) {
      score = -negamax(depth - 1, -beta, -alpha, ply + 1);
    } else {
      int r = 0;
      if (depth >= 3 && i >= 4 && quiet && !inCheck) {
        bool givesCheck = attacked(king_pos[turn], turn ^ 1);
        if (!givesCheck) {
          r = 1;
          if (depth >= 5 && i >= 8) r = 2;
        }
      }
      score = -negamax(depth - 1 - r, -alpha - 1, -alpha, ply + 1);
      if (score > alpha && r > 0)
        score = -negamax(depth - 1, -alpha - 1, -alpha, ply + 1);
      if (score > alpha && score < beta)
        score = -negamax(depth - 1, -beta, -alpha, ply + 1);
    }
    unmake_move();
    if (stop_search) return 0;
    if (score > best) {
      best = score;
      bestMove = m;
      if (ply == 0) root_best = m;
    }
    if (score > alpha) alpha = score;
    if (alpha >= beta) {
      if (quiet && ply > 0) {
        uint32_t pm = pack_move(m);
        int kp = ply & 63;
        if (killer[kp][0] != pm) {
          killer[kp][1] = killer[kp][0];
          killer[kp][0] = pm;
        }
        int hi = hist_index(m);
        int hv = history[turn][hi] + depth * depth;
        if (hv > 200) hv = 200;
        history[turn][hi] = (uint8_t)hv;
      }
      break;
    }
  }
  if (ply > 0 && !stop_search && halfmove < 80 && best > -15000 && best < 15000) {
    TTEntry *c = &tt[pos_key & (TT_SIZE - 1)];
    if (c->key == pos_key || c->depth <= depth) {
      uint8_t flag = TT_EXACT;
      if (alpha >= beta) flag = TT_LOWER;
      else if (alpha == a0) flag = TT_UPPER;
      c->key = pos_key;
      c->move = pack_move(bestMove);
      c->score = (int16_t)best;
      c->depth = (uint8_t)depth;
      c->flag = flag;
    }
  }
  return best;
}

void chess_reset() {
  memset(board, 0, sizeof(board));
  static const int8_t back[8] = {ROOK, KNIGHT, BISHOP, QUEEN, KING, BISHOP, KNIGHT, ROOK};
  for (int f = 0; f < 8; f++) {
    board[f] = back[f];
    board[16 + f] = PAWN;
    board[96 + f] = (int8_t)(PAWN | 8);
    board[112 + f] = (int8_t)(back[f] | 8);
  }
  turn = 0;
  ep = -1;
  castle = 15;
  halfmove = 0;
  king_pos[0] = 4;
  king_pos[1] = 116;
  undo_sp = 0;
  zobrist_init();
  pos_key = zobrist();
  bb_rebuild();
}

bool chess_set_fen(const char *fen) {
  int8_t tmp[128];
  memset(tmp, 0, sizeof(tmp));
  int r = 7, f = 0;
  const char *s = fen;
  for (; *s && *s != ' '; s++) {
    char c = *s;
    if (c == '/') {
      if (f != 8 || r == 0) return false;
      r--; f = 0;
    } else if (c >= '1' && c <= '8') {
      f += c - '0';
      if (f > 8) return false;
    } else {
      int t = 0;
      switch (c) {
        case 'P': t = PAWN; break;
        case 'N': t = KNIGHT; break;
        case 'B': t = BISHOP; break;
        case 'R': t = ROOK; break;
        case 'Q': t = QUEEN; break;
        case 'K': t = KING; break;
        case 'p': t = PAWN | 8; break;
        case 'n': t = KNIGHT | 8; break;
        case 'b': t = BISHOP | 8; break;
        case 'r': t = ROOK | 8; break;
        case 'q': t = QUEEN | 8; break;
        case 'k': t = KING | 8; break;
        default: return false;
      }
      if (f > 7) return false;
      tmp[r * 16 + f] = (int8_t)t;
      f++;
    }
  }
  if (r != 0 || f != 8) return false;
  while (*s == ' ') s++;
  if (*s != 'w' && *s != 'b') return false;
  int n_turn = (*s == 'b') ? 1 : 0;
  s++;
  while (*s == ' ') s++;
  int n_castle = 0;
  if (*s == '-') {
    s++;
  } else {
    if (!*s) return false;
    for (; *s && *s != ' '; s++) {
      switch (*s) {
        case 'K': n_castle |= 1; break;
        case 'Q': n_castle |= 2; break;
        case 'k': n_castle |= 4; break;
        case 'q': n_castle |= 8; break;
        default: return false;
      }
    }
  }
  while (*s == ' ') s++;
  int n_ep = -1;
  if (*s == '-') {
    s++;
  } else if (*s) {
    int file = s[0] - 'a', rank = s[1] - '1';
    if (!s[1] || file < 0 || file > 7 || rank < 0 || rank > 7) return false;
    n_ep = rank * 16 + file;
    s += 2;
  }
  while (*s == ' ') s++;
  int n_half = 0;
  if (*s >= '0' && *s <= '9') n_half = atoi(s);

  int kp[2] = {-1, -1};
  for (int sq = 0; sq < 128; sq++) {
    if (!on_board(sq)) continue;
    if (tmp[sq] == KING) kp[0] = sq;
    else if (tmp[sq] == (KING | 8)) kp[1] = sq;
  }
  if (kp[0] < 0 || kp[1] < 0) return false;

  memcpy(board, tmp, sizeof(tmp));
  turn = n_turn;
  castle = n_castle;
  ep = n_ep;
  halfmove = n_half;
  king_pos[0] = kp[0];
  king_pos[1] = kp[1];
  undo_sp = 0;
  zobrist_init();
  pos_key = zobrist();
  bb_rebuild();
  return true;
}

static void fput(char *out, int max, int *k, char c) {
  if (*k < max - 1) out[(*k)++] = c;
}

static void fstr(char *out, int max, int *k, const char *s) {
  while (*s) fput(out, max, k, *s++);
}

static void fnum(char *out, int max, int *k, int v) {
  char buf[12];
  int n = 0;
  if (v == 0) buf[n++] = '0';
  while (v > 0) { buf[n++] = (char)('0' + v % 10); v /= 10; }
  while (n > 0) fput(out, max, k, buf[--n]);
}

void chess_fen(char *out, int max) {
  if (max <= 0) return;
  int k = 0;
  for (int r = 7; r >= 0; r--) {
    int empty = 0;
    for (int f = 0; f < 8; f++) {
      int8_t p = board[r * 16 + f];
      if (!p) { empty++; continue; }
      if (empty) { fput(out, max, &k, (char)('0' + empty)); empty = 0; }
      char c = " PNBRQK"[p & 7];
      if (p & 8) c += 32;
      fput(out, max, &k, c);
    }
    if (empty) fput(out, max, &k, (char)('0' + empty));
    if (r > 0) fput(out, max, &k, '/');
  }
  fput(out, max, &k, ' ');
  fput(out, max, &k, turn ? 'b' : 'w');
  fput(out, max, &k, ' ');
  if (castle) {
    if (castle & 1) fput(out, max, &k, 'K');
    if (castle & 2) fput(out, max, &k, 'Q');
    if (castle & 4) fput(out, max, &k, 'k');
    if (castle & 8) fput(out, max, &k, 'q');
  } else {
    fput(out, max, &k, '-');
  }
  fput(out, max, &k, ' ');
  if (ep >= 0) {
    fput(out, max, &k, (char)('a' + (ep & 7)));
    fput(out, max, &k, (char)('1' + (ep >> 4)));
  } else {
    fput(out, max, &k, '-');
  }
  fput(out, max, &k, ' ');
  fnum(out, max, &k, halfmove);
  fstr(out, max, &k, " 1");
  out[k] = 0;
}

int chess_turn() { return turn; }

int8_t chess_piece(int sq) {
  if (!on_board(sq)) return 0;
  return board[sq];
}

int chess_in_check(int color) { return attacked(king_pos[color], color ^ 1) ? 1 : 0; }

int chess_game_status() {
  Move list[256];
  int n = gen_legal(list, 256);
  if (n == 0) return chess_in_check(turn) ? 1 : 2;
  if (halfmove >= 100) return 3; // regla de 50 jugadas
  uint64_t cur = zobrist();
  int seen = 0;
  for (int i = undo_sp - 2; i >= 0; i -= 2)
    if (undo_stack[i].hash == cur && ++seen >= 2) return 4; // tercera repeticion
  return 0;
}

int chess_history() { return undo_sp; }

int chess_legal_moves(Move *out, int max) { return gen_legal(out, max); }

// La pila de undo solo guarda las ultimas 100 medias jugadas: suficiente
// para repetir/detectar tablas y evita desbordarla en partidas largas.
void chess_make(Move m) {
  make_move(m);
  if (undo_sp > 100) {
    memmove(undo_stack, undo_stack + (undo_sp - 100), 100 * sizeof(Undo));
    undo_sp = 100;
  }
}

void chess_unmake() {
  if (undo_sp > 0) unmake_move();
}

bool chess_parse_move(const char *txt, Move *out) {
  while (*txt == ' ') txt++;
  int f1 = txt[0] - 'a', r1 = txt[1] - '1';
  if (f1 < 0 || f1 > 7 || r1 < 0 || r1 > 7) return false;
  const char *p = txt + 2;
  if (*p == '-' || *p == 'x') p++;
  int f2 = p[0] - 'a', r2 = p[1] - '1';
  if (f2 < 0 || f2 > 7 || r2 < 0 || r2 > 7) return false;
  p += 2;
  while (*p == ' ') p++;
  int promo = 0;
  if (*p) {
    switch (*p | 0x20) {
      case 'q': promo = QUEEN; break;
      case 'r': promo = ROOK; break;
      case 'b': promo = BISHOP; break;
      case 'n': promo = KNIGHT; break;
      default: return false;
    }
  }
  out->from = (uint8_t)(r1 * 16 + f1);
  out->to = (uint8_t)(r2 * 16 + f2);
  out->promo = (uint8_t)promo;
  return true;
}

Move chess_search(unsigned long tiempo_ms, int max_depth) {
  zobrist_init();
  pos_key = zobrist();
  if (max_depth > 0 && max_depth <= 5) {
    Move bm = chess_book_move();
    if (bm.from != bm.to) {
      last_depth = 0;
      last_score = 0;
      return bm;
    }
  }
  deadline = ahora_ms() + tiempo_ms;
  stop_search = false;
  nodes = 0;
  memset(killer, 0, sizeof(killer));
  memset(history, 0, sizeof(history));
  root_hint = 0;
  Move list[256];
  int n = gen_legal(list, 256);
  Move none = {0, 0, 0};
  if (n == 0) return none;
  Move best = list[0];
  Move prev = list[0];
  last_depth = 0;
  last_score = 0;
  int limit = max_depth > 0 ? max_depth : 64;
  if (limit > 64) limit = 64;
  for (int d = 1; d <= limit; d++) {
    root_hint = (d > 1) ? pack_move(prev) : 0;
    root_best = list[0];
    int score = negamax(d, -INF, INF, 0);
    if (stop_search) break;
    best = root_best;
    prev = best;
    last_depth = d;
    last_score = score;
    if (score > MATE - 100 || score < -MATE + 100) break;
    if (ahora_ms() >= deadline) break;
  }
  return best;
}

int chess_last_depth() { return last_depth; }
int chess_last_score() { return last_score; }

Move chess_random_move() {
  Move list[256];
  int n = gen_legal(list, 256);
  Move none = {0, 0, 0};
  if (n == 0) return none;
  zobrist_init();
  rng_state ^= (uint64_t)(ahora_ms() + 1) * 0x9E3779B97F4A7C15ull;
  rng_state |= 1;
  return list[rnd64() % (uint64_t)n];
}
