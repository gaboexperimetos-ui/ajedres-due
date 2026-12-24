#include "protocol.h"
#include "chess.h"

struct Out {
  char *b;
  int max;
  int k;
  Out(char *buf, int m) : b(buf), max(m), k(0) {}
  void c(char x) { if (k < max - 1) b[k++] = x; }
  void s(const char *x) { while (*x) c(*x++); }
  void num(long v) {
    char t[16];
    int n = 0;
    if (v < 0) { c('-'); v = -v; }
    if (v == 0) t[n++] = '0';
    while (v > 0) { t[n++] = (char)('0' + v % 10); v /= 10; }
    while (n > 0) c(t[--n]);
  }
  void finish() { if (max > 0) b[k < max ? k : max - 1] = 0; }
};

static bool starts(const char *s, const char *p) {
  while (*p) if (*s++ != *p++) return false;
  return true;
}

static bool parse_int(const char *s, int *v) {
  while (*s == ' ') s++;
  if (*s < '0' || *s > '9') return false;
  int n = 0;
  while (*s >= '0' && *s <= '9') n = n * 10 + (*s++ - '0');
  *v = n;
  return true;
}

static bool parse_sq(const char *s, int *sq) {
  if (s[0] < 'a' || s[0] > 'h' || s[1] < '1' || s[1] > '8') return false;
  *sq = (s[1] - '1') * 16 + (s[0] - 'a');
  return true;
}

static void uci_of(Move m, char *s) {
  int n = 0;
  s[n++] = (char)('a' + (m.from & 7));
  s[n++] = (char)('1' + (m.from >> 4));
  s[n++] = (char)('a' + (m.to & 7));
  s[n++] = (char)('1' + (m.to >> 4));
  if (m.promo) s[n++] = " pnbrqk"[m.promo];
  s[n] = 0;
}

static void reply_pos(Out &o, const char *tag) {
  char fen[128];
  chess_fen(fen, sizeof(fen));
  o.s(tag);
  o.c(' '); o.num(chess_game_status());
  o.c(' '); o.num(chess_in_check(chess_turn()) ? 1 : 0);
  o.c(' '); o.s(fen);
}

static void reply_move(Out &o, const char *tag, Move m) {
  char uci[8];
  uci_of(m, uci);
  o.s(tag);
  o.c(' '); o.s(uci);
  o.c(' '); o.num(chess_game_status());
  o.c(' '); o.num(chess_in_check(chess_turn()) ? 1 : 0);
  char fen[128];
  chess_fen(fen, sizeof(fen));
  o.c(' '); o.s(fen);
}

static bool find_legal(const char *txt, Move *out) {
  Move parsed;
  if (!chess_parse_move(txt, &parsed)) return false;
  Move list[256];
  int n = chess_legal_moves(list, 256);
  int idx = -1;
  for (int i = 0; i < n; i++) {
    if (list[i].from != parsed.from || list[i].to != parsed.to) continue;
    if (parsed.promo) {
      if (list[i].promo == parsed.promo) { idx = i; break; }
    } else {
      if (idx < 0) idx = i;
      if (list[i].promo == QUEEN) { idx = i; break; }
    }
  }
  if (idx < 0) return false;
  *out = list[idx];
  return true;
}

// (nivel 1..5) profundidad maxima y tiempo. Nivel 1 juega al azar entre las
// jugadas legales; nivel 5 busca hasta agotar el tiempo (15 s de la web).
static const int LEVEL_DEPTH[5] = {0, 2, 3, 5, 64};
static const unsigned long LEVEL_MS[5] = {0, 300, 800, 1800, 12000};

bool proto_handle(const char *line, char *out, int max_out) {
  Out o(out, max_out);
  while (*line == ' ') line++;
  if (!*line) return false;

  if (starts(line, "ping")) {
    o.s("pong");
  } else if (starts(line, "new")) {
    chess_reset();
    reply_pos(o, "pos");
  } else if (starts(line, "fen ")) {
    if (chess_set_fen(line + 4)) reply_pos(o, "pos");
    else o.s("err fen");
  } else if (starts(line, "legal ")) {
    const char *arg = line + 6;
    while (*arg == ' ') arg++;
    int sq;
    if (!parse_sq(arg, &sq)) {
      o.s("err sq");
    } else {
      Move list[256];
      int n = chess_legal_moves(list, 256);
      bool seen[128] = {false};
      o.s("moves ");
      o.c(arg[0]);
      o.c(arg[1]);
      for (int i = 0; i < n; i++) {
        if (list[i].from != sq || seen[list[i].to]) continue;
        seen[list[i].to] = true;
        o.c(' ');
        o.c((char)('a' + (list[i].to & 7)));
        o.c((char)('1' + (list[i].to >> 4)));
      }
    }
  } else if (starts(line, "move ")) {
    const char *arg = line + 5;
    while (*arg == ' ') arg++;
    Move m;
    if (!find_legal(arg, &m)) {
      o.s("err illegal");
    } else {
      chess_make(m);
      reply_move(o, "ok", m);
    }
  } else if (starts(line, "go")) {
    int level = 0;
    if (!parse_int(line + 2, &level) || level < 1 || level > 5) {
      o.s("err level");
    } else if (chess_game_status() != 0) {
      o.s("err over");
    } else {
      Move m = (level == 1) ? chess_random_move()
                            : chess_search(LEVEL_MS[level - 1], LEVEL_DEPTH[level - 1]);
      if (m.from == m.to) {
        o.s("err move");
      } else {
        chess_make(m);
        reply_move(o, "best", m);
      }
    }
  } else {
    o.s("err cmd");
  }
  o.finish();
  return true;
}
