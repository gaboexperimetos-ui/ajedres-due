#include "../chess/protocol.h"
#include "../chess/chess.h"
#include <chrono>
#include <cstdio>
#include <cstring>

static std::chrono::steady_clock::time_point t0;

unsigned long ahora_ms() {
  return (unsigned long)std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::steady_clock::now() - t0).count();
}

static int fails = 0;

static void cmd(const char *in, const char *want) {
  char out[200];
  bool ok = proto_handle(in, out, sizeof(out));
  bool pass = ok && std::strcmp(out, want) == 0;
  if (!pass) {
    std::printf("FAIL %-24s -> %s\n     want %s\n", in, ok ? out : "(nada)", want);
    fails++;
  }
}

static void cmd_prefix(const char *in, const char *prefix, int *status, int *check) {
  char out[200];
  bool ok = proto_handle(in, out, sizeof(out));
  size_t n = std::strlen(prefix);
  bool pass = ok && std::strncmp(out, prefix, n) == 0;
  if (pass && status) {
    // <tag> <uci> <st> <chk> <fen>
    const char *p = out + n;
    int st = 0, chk = 0;
    if (std::sscanf(p, "%d %d", &st, &chk) == 2) {
      *status = st;
      *check = chk;
    } else {
      pass = false;
    }
  }
  if (!pass) {
    std::printf("FAIL %-24s -> %s\n     want prefijo %s\n", in, ok ? out : "(nada)", prefix);
    fails++;
  }
}

int main() {
  t0 = std::chrono::steady_clock::now();

  char out[200];
  proto_handle("new", out, sizeof(out));
  if (std::strcmp(out, "pos 0 0 rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1") != 0) {
    std::printf("FAIL new -> %s\n", out);
    fails++;
  }

  cmd("ping", "pong");
  cmd("legal e2", "moves e2 e3 e4");
  cmd("legal e7", "moves e7");
  cmd("moves", "err cmd"); // sin espacio no es comando valido
  cmd("move e2e5", "err illegal");
  cmd("move e7e5", "err illegal");
  cmd("move e2e4", "ok e2e4 0 0 rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq e3 0 1");
  cmd("move e2e4", "err illegal");
  cmd("legal e7", "moves e7 e6 e5");
  cmd("move g8f6", "ok g8f6 0 0 rnbqkb1r/pppppppp/5n2/8/4P3/8/PPPP1PPP/RNBQKBNR w KQkq - 1 1");
  cmd("go 9", "err level");
  cmd("go", "err level");
  cmd_prefix("go 1", "best ", nullptr, nullptr);
  cmd("fen nope", "err fen");
  cmd("legal e9", "err sq");
  cmd("xyz", "err cmd");

  // jaque mate del loco: 1.f3 e5 2.g4 Qh4#
  proto_handle("new", out, sizeof(out));
  cmd("move f2f3", "ok f2f3 0 0 rnbqkbnr/pppppppp/8/8/8/5P2/PPPPP1PP/RNBQKBNR b KQkq - 0 1");
  cmd("move e7e5", "ok e7e5 0 0 rnbqkbnr/pppp1ppp/8/4p3/8/5P2/PPPPP1PP/RNBQKBNR w KQkq e6 0 1");
  cmd("move g2g4", "ok g2g4 0 0 rnbqkbnr/pppp1ppp/8/4p3/6P1/5P2/PPPPP2P/RNBQKBNR b KQkq g3 0 1");
  int st = -1, chk = -1;
  cmd_prefix("move d8h4", "ok d8h4 ", &st, &chk);
  if (st != 1 || chk != 1) { std::printf("FAIL mate st=%d chk=%d\n", st, chk); fails++; }
  cmd("legal e1", "moves e1");
  cmd("go 1", "err over");

  // Tablas por 50 jugadas: el protocolo informa estado 3 y rechaza go.
  cmd("fen 8/8/4k3/8/8/4K3/4P3/8 w - - 100 1", "pos 3 0 8/8/4k3/8/8/4K3/4P3/8 w - - 100 1");
  cmd("go 1", "err over");

  // Tablas por repeticion triple: estado 4 tras repetir la posicion inicial.
  proto_handle("new", out, sizeof(out));
  const char *rep[] = {"g1f3", "g8f6", "f3g1", "f6g8", "g1f3", "g8f6", "f3g1"};
  for (int i = 0; i < 7; i++) {
    char mv[16];
    std::snprintf(mv, sizeof(mv), "move %s", rep[i]);
    cmd_prefix(mv, "ok ", nullptr, nullptr);
  }
  cmd_prefix("move f6g8", "ok f6g8 4 ", nullptr, nullptr);

  // Promocion: peon blanco en a7 -> a8q
  cmd("fen 8/P6k/8/8/8/8/7K/8 w - - 0 1", "pos 0 0 8/P6k/8/8/8/8/7K/8 w - - 0 1");
  cmd_prefix("move a7a8q", "ok a7a8q ", nullptr, nullptr);
  cmd("fen 8/P6k/8/8/8/8/7K/8 w - - 0 1", "pos 0 0 8/P6k/8/8/8/8/7K/8 w - - 0 1");
  cmd_prefix("move a7a8", "ok a7a8q ", nullptr, nullptr);

  // Libro de aperturas: el nivel 2 debe usar la jugada guardada.
  chess_reset();
  Move bm = chess_book_move();
  char want[32];
  int k = std::snprintf(want, sizeof(want), "best %c%c%c%c",
                        'a' + (bm.from & 7), '1' + (bm.from >> 4),
                        'a' + (bm.to & 7), '1' + (bm.to >> 4));
  if (bm.promo && k > 0 && k < (int)sizeof(want) - 2) want[k++] = " pnbrqk"[bm.promo];
  want[k++] = ' ';
  want[k] = 0;
  proto_handle("new", out, sizeof(out));
  st = -1;
  chk = -1;
  cmd_prefix("go 2", want, &st, &chk);
  if (st != 0 || chk != 0) { std::printf("FAIL go 2 libro st=%d chk=%d\n", st, chk); fails++; }

  if (fails) {
    std::printf("\n%d FALLOS\n", fails);
    return 1;
  }
  std::printf("Protocolo OK\n");
  return 0;
}
