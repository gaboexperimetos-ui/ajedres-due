#include "../chess/chess.h"
#include <chrono>
#include <cstdio>
#include <cstring>

static std::chrono::steady_clock::time_point t0;

unsigned long ahora_ms() {
  return (unsigned long)std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::steady_clock::now() - t0).count();
}

static long perft(int depth) {
  Move list[256];
  int n = chess_legal_moves(list, 256);
  if (depth <= 1) return n;
  long total = 0;
  for (int i = 0; i < n; i++) {
    chess_make(list[i]);
    total += perft(depth - 1);
    chess_unmake();
  }
  return total;
}

static int fails = 0;

static void check(const char *name, long got, long want) {
  if (got == want) {
    std::printf("OK   %-24s %ld\n", name, got);
  } else {
    std::printf("FAIL %-24s got %ld want %ld\n", name, got, want);
    fails++;
  }
}

static void perft_fen(const char *name, const char *fen, int depth, long want) {
  if (!chess_set_fen(fen)) {
    std::printf("FAIL %-24s FEN invalido\n", name);
    fails++;
    return;
  }
  check(name, perft(depth), want);
}

int main() {
  t0 = std::chrono::steady_clock::now();

  chess_reset();
  check("inicio d1", perft(1), 20);
  check("inicio d2", perft(2), 400);
  check("inicio d3", perft(3), 8902);
  check("inicio d4", perft(4), 197281);

  const char *kiwi = "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1";
  perft_fen("kiwipete d1", kiwi, 1, 48);
  perft_fen("kiwipete d2", kiwi, 2, 2039);
  perft_fen("kiwipete d3", kiwi, 3, 97862);

  const char *pos3 = "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1";
  perft_fen("pos3 d1", pos3, 1, 14);
  perft_fen("pos3 d2", pos3, 2, 191);
  perft_fen("pos3 d3", pos3, 3, 2812);
  perft_fen("pos3 d4", pos3, 4, 43238);

  const char *pos4 = "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1";
  perft_fen("pos4 d1", pos4, 1, 6);
  perft_fen("pos4 d2", pos4, 2, 264);
  perft_fen("pos4 d3", pos4, 3, 9467);

  const char *pos5 = "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8";
  perft_fen("pos5 d1", pos5, 1, 44);
  perft_fen("pos5 d2", pos5, 2, 1486);
  perft_fen("pos5 d3", pos5, 3, 62379);

  chess_reset();
  char fen[96];
  chess_fen(fen, sizeof(fen));
  if (std::strcmp(fen, "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1") == 0)
    std::printf("OK   fen de inicio\n");
  else { std::printf("FAIL fen de inicio: %s\n", fen); fails++; }
  Move m = chess_search(300);
  Move list[256];
  int n = chess_legal_moves(list, 256);
  bool legal = false;
  for (int i = 0; i < n; i++)
    if (list[i].from == m.from && list[i].to == m.to && list[i].promo == m.promo) legal = true;
  if (legal) std::printf("OK   busqueda jugada legal\n");
  else { std::printf("FAIL busqueda jugada legal\n"); fails++; }

  // Libro de aperturas aprendido por autojuego: debe tener entradas y el
  // nivel 2 (profundidad 2) debe devolver exactamente la jugada del libro.
  chess_reset();
  Move bm = chess_book_move();
  n = chess_legal_moves(list, 256);
  legal = false;
  for (int i = 0; i < n; i++)
    if (list[i].from == bm.from && list[i].to == bm.to && list[i].promo == bm.promo) legal = true;
  if (chess_book_size() > 0 && legal) std::printf("OK   libro de aperturas (%d entradas)\n", chess_book_size());
  else { std::printf("FAIL libro de aperturas size=%d legal=%d\n", chess_book_size(), legal ? 1 : 0); fails++; }
  Move lvl2 = chess_search(300, 2);
  if (bm.from != bm.to && lvl2.from == bm.from && lvl2.to == bm.to && lvl2.promo == bm.promo)
    std::printf("OK   nivel 2 usa el libro\n");
  else { std::printf("FAIL nivel 2 usa el libro\n"); fails++; }

  // Tablas: regla de 50 jugadas, repeticion triple y prioridad del mate.
  if (chess_set_fen("8/8/4k3/8/8/4K3/4P3/8 w - - 100 1"))
    check("tablas 50 jugadas", chess_game_status(), 3);
  else { std::printf("FAIL fen 50 jugadas\n"); fails++; }
  if (chess_set_fen("7k/6Q1/6K1/8/8/8/8/8 b - - 100 1"))
    check("mate antes que 50", chess_game_status(), 1);
  else { std::printf("FAIL fen mate\n"); fails++; }
  chess_reset();
  const char *loop_moves[] = {"g1f3", "g8f6", "f3g1", "f6g8", "g1f3", "g8f6", "f3g1", "f6g8"};
  for (int i = 0; i < 8; i++) {
    Move lm;
    if (chess_parse_move(loop_moves[i], &lm)) chess_make(lm);
  }
  check("tablas repeticion", chess_game_status(), 4);

  std::printf(fails ? "\n%d FALLOS\n" : "\nTodo OK\n", fails);
  return fails ? 1 : 0;
}
