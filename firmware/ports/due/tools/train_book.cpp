// Entrenador de libro de aperturas por autojuego.
// Juega partidas motor contra motor desde varios prefijos de apertura, anota
// las jugadas de las primeras plies y guarda por posicion la que mejor
// resultado (victoria/tablas) dio al bando que la jugo.
#include "../chess/chess.h"
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

static std::chrono::steady_clock::time_point t0;

unsigned long ahora_ms() {
  return (unsigned long)std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::steady_clock::now() - t0).count();
}

static const char *PREFIXES[] = {
  "e2e4 e7e5", "e2e4 c7c5", "e2e4 e7e6", "e2e4 c7c6",
  "e2e4 d7d5", "e2e4 g8f6", "e2e4 d7d6", "e2e4 g7g6",
  "d2d4 d7d5", "d2d4 g8f6", "d2d4 e7e6", "d2d4 g7g6",
  "d2d4 c7c5", "d2d4 d7d6", "g1f3 d7d5", "g1f3 g8f6",
  "g1f3 c7c5", "c2c4 e7e5", "c2c4 c7c5", "c2c4 g8f6",
  "c2c4 e7e6", "b1c3 d7d5", "b2b3 e7e5", "f2f4 d7d5",
  "e2e4 e7e5 g1f3 b8c6", "e2e4 c7c5 g1f3 d7d6",
  "d2d4 d7d5 c2c4 e7e6", "d2d4 g8f6 c2c4 g7g6",
  "d2d4 g8f6 c2c4 e7e6", "e2e4 e7e6 d2d4 d7d5",
  "c2c4 g8f6 b1c3 e7e5", "g1f3 g8f6 c2c4 e7e6",
};

struct Variant {
  int white_depth;
  int black_depth;
  unsigned long ms;
};

static const Variant VARIANTS[] = {
  {6, 6, 800},
  {7, 6, 1500},
  {6, 7, 1500},
};

static uint16_t pack16(Move m) {
  int f = ((m.from >> 4) << 3) | (m.from & 7);
  int t = ((m.to >> 4) << 3) | (m.to & 7);
  return (uint16_t)(f | (t << 6) | ((m.promo & 7) << 12));
}

static Move unpack16(uint16_t v) {
  Move m;
  int f = v & 63, t = (v >> 6) & 63;
  m.from = (uint8_t)(((f >> 3) << 4) | (f & 7));
  m.to = (uint8_t)(((t >> 3) << 4) | (t & 7));
  m.promo = (uint8_t)((v >> 12) & 7);
  return m;
}

static std::string uci_of(Move m) {
  char s[8];
  int n = 0;
  s[n++] = (char)('a' + (m.from & 7));
  s[n++] = (char)('1' + (m.from >> 4));
  s[n++] = (char)('a' + (m.to & 7));
  s[n++] = (char)('1' + (m.to >> 4));
  if (m.promo) s[n++] = " pnbrqk"[m.promo];
  s[n] = 0;
  return std::string(s);
}

static bool find_legal(const std::string &txt, Move *out) {
  Move parsed;
  if (!chess_parse_move(txt.c_str(), &parsed)) return false;
  Move list[256];
  int n = chess_legal_moves(list, 256);
  for (int i = 0; i < n; i++) {
    if (list[i].from != parsed.from || list[i].to != parsed.to) continue;
    if (parsed.promo) {
      if (list[i].promo == parsed.promo) { *out = list[i]; return true; }
    } else if (list[i].promo == 0 || list[i].promo == QUEEN) {
      *out = list[i];
      return true;
    }
  }
  return false;
}

static std::vector<std::string> split_moves(const char *line) {
  std::vector<std::string> out;
  std::istringstream in(line);
  std::string m;
  while (in >> m) out.push_back(m);
  return out;
}

struct Tally {
  int wins = 0;
  int draws = 0;
  int losses = 0;
};

struct Record {
  uint64_t key;
  uint16_t move;
  int mover;
};

static int play_game(const std::vector<std::string> &prefix, const Variant &v,
                     int max_plies, int book_plies,
                     std::map<std::pair<uint64_t, uint16_t>, Tally> &stats) {
  chess_reset();
  std::vector<Record> recs;
  std::map<uint64_t, int> seen;
  seen[chess_hash()] = 1;
  int status = chess_game_status();
  int ply = 0;
  while (status == 0 && ply < max_plies) {
    int mover = chess_turn();
    uint64_t key = chess_hash();
    Move m = {0, 0, 0};
    if (ply < (int)prefix.size()) {
      if (!find_legal(prefix[ply], &m)) {
        std::fprintf(stderr, "prefijo ilegal en ply %d: %s\n", ply, prefix[ply].c_str());
        return -1;
      }
    } else {
      int depth = (mover == 0) ? v.white_depth : v.black_depth;
      m = chess_search(v.ms, depth);
    }
    if (m.from == m.to) break;
    if (ply < book_plies) recs.push_back({key, pack16(m), mover});
    chess_make(m);
    ply++;
    status = chess_game_status();
    if (status == 0) {
      uint64_t h = chess_hash();
      int c = ++seen[h];
      if (c >= 3) { status = 3; break; }
    }
  }
  int winner = (status == 1) ? (chess_turn() ^ 1) : -1;
  for (size_t i = 0; i < recs.size(); i++) {
    Tally &t = stats[std::make_pair(recs[i].key, recs[i].move)];
    if (winner < 0) t.draws++;
    else if (winner == recs[i].mover) t.wins++;
    else t.losses++;
  }
  return 0;
}

struct Candidate {
  uint16_t move;
  int wins;
  int draws;
  int losses;
};

static bool passes(const Candidate &c) {
  int total = c.wins + c.draws + c.losses;
  return total > 0 && 2 * c.wins + c.draws >= total;
}

static bool better(const Candidate &a, const Candidate &b) {
  int ta = a.wins + a.draws + a.losses;
  int tb = b.wins + b.draws + b.losses;
  long long sa = 2LL * a.wins + a.draws;
  long long sb = 2LL * b.wins + b.draws;
  long long lhs = sa * tb, rhs = sb * ta;
  if (lhs != rhs) return lhs > rhs;
  if (ta != tb) return ta > tb;
  if (a.wins != b.wins) return a.wins > b.wins;
  return a.move < b.move;
}

int main(int argc, char **argv) {
  t0 = std::chrono::steady_clock::now();
  const char *out_path = "chess/book_data.h";
  int max_plies = 80;
  int book_plies = 16;
  int n_variants = 3;
  for (int i = 1; i < argc; i++) {
    if (!std::strcmp(argv[i], "--out") && i + 1 < argc) out_path = argv[++i];
    else if (!std::strcmp(argv[i], "--max-plies") && i + 1 < argc) max_plies = std::atoi(argv[++i]);
    else if (!std::strcmp(argv[i], "--book-plies") && i + 1 < argc) book_plies = std::atoi(argv[++i]);
    else if (!std::strcmp(argv[i], "--variants") && i + 1 < argc) n_variants = std::atoi(argv[++i]);
    else {
      std::fprintf(stderr, "uso: %s [--out ruta] [--max-plies N] [--book-plies N] [--variants N]\n", argv[0]);
      return 2;
    }
  }
  if (n_variants < 1 || n_variants > 3) n_variants = 3;
  if (max_plies < 1) max_plies = 1;
  if (book_plies < 1) book_plies = 1;

  int n_prefixes = (int)(sizeof(PREFIXES) / sizeof(PREFIXES[0]));
  std::map<std::pair<uint64_t, uint16_t>, Tally> stats;
  int games = 0;
  for (int p = 0; p < n_prefixes; p++) {
    std::vector<std::string> prefix = split_moves(PREFIXES[p]);
    for (int v = 0; v < n_variants; v++) {
      int r = play_game(prefix, VARIANTS[v], max_plies, book_plies, stats);
      if (r < 0) return 1;
      games++;
    }
    std::printf("prefijo %d/%d\r", p + 1, n_prefixes);
    std::fflush(stdout);
  }
  std::printf("\n");

  // Reagrupar por hash de posicion (las claves ya vienen ordenadas).
  std::map<uint32_t, Candidate> chosen;
  std::map<uint32_t, uint64_t> used;
  uint64_t cur_key = 0;
  std::vector<Candidate> group;
  auto flush = [&]() {
    if (group.empty()) return;
    int best = -1;
    for (size_t i = 0; i < group.size(); i++)
      if (passes(group[i]) && (best < 0 || better(group[i], group[best]))) best = (int)i;
    if (best >= 0) {
      uint32_t k32 = (uint32_t)(cur_key >> 32);
      std::map<uint32_t, uint64_t>::iterator it = used.find(k32);
      if (it == used.end() || it->second == cur_key) {
        used[k32] = cur_key;
        chosen[k32] = group[best];
      }
    }
    group.clear();
  };
  for (std::map<std::pair<uint64_t, uint16_t>, Tally>::const_iterator it = stats.begin();
       it != stats.end(); ++it) {
    if (it->first.first != cur_key) {
      flush();
      cur_key = it->first.first;
    }
    Candidate c;
    c.move = it->first.second;
    c.wins = it->second.wins;
    c.draws = it->second.draws;
    c.losses = it->second.losses;
    group.push_back(c);
  }
  flush();

  FILE *f = std::fopen(out_path, "w");
  if (!f) {
    std::fprintf(stderr, "no se puede escribir %s\n", out_path);
    return 1;
  }
  std::fprintf(f, "// Generado por tools/train_book: libro de aperturas por autojuego.\n");
  std::fprintf(f, "#pragma once\n#include <stdint.h>\n\n");
  std::fprintf(f, "struct BookEntry {\n  uint32_t key;\n  uint16_t move;\n};\n\n");
  if (chosen.empty()) {
    std::fprintf(f, "static const int CHESS_BOOK_N = 0;\n");
    std::fprintf(f, "static const BookEntry CHESS_BOOK[1] = {{0u, 0u}};\n");
  } else {
    std::fprintf(f, "static const int CHESS_BOOK_N = %d;\n", (int)chosen.size());
    std::fprintf(f, "static const BookEntry CHESS_BOOK[%d] = {\n", (int)chosen.size());
    for (std::map<uint32_t, Candidate>::const_iterator it = chosen.begin(); it != chosen.end(); ++it)
      std::fprintf(f, "  {0x%08xu, 0x%04xu},\n", (unsigned)it->first, (unsigned)it->second.move);
    std::fprintf(f, "};\n");
  }
  std::fclose(f);

  // Linea principal del libro para una comprobacion rapida.
  std::printf("Partidas: %d  Entradas: %d  Tiempo: %lu ms\n",
              games, (int)chosen.size(), ahora_ms());
  std::vector<std::string> line;
  chess_reset();
  for (int ply = 0; ply < book_plies; ply++) {
    if (chess_game_status() != 0) break;
    uint64_t h = chess_hash();
    uint32_t k32 = (uint32_t)(h >> 32);
    std::map<uint32_t, Candidate>::const_iterator it = chosen.find(k32);
    if (it == chosen.end()) break;
    Move m = unpack16(it->second.move);
    line.push_back(uci_of(m));
    chess_make(m);
  }
  std::printf("Linea principal:");
  for (size_t i = 0; i < line.size(); i++) std::printf(" %s", line[i].c_str());
  std::printf("\n");
  return 0;
}
