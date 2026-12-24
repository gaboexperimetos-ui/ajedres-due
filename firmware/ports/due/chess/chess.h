#pragma once
#include <stdint.h>

enum { EMPTY = 0, PAWN = 1, KNIGHT = 2, BISHOP = 3, ROOK = 4, QUEEN = 5, KING = 6 };

// 0 = blancas, 1 = negras.
// Pieza: 1..6 blanca (P,N,B,R,Q,K), 9..14 negra (tipo | 8). 0 = vacio.
struct Move {
  uint8_t from;
  uint8_t to;
  uint8_t promo; // 0 o tipo destino (2..5)
};

unsigned long ahora_ms();

void chess_reset();
bool chess_set_fen(const char *fen);
void chess_fen(char *out, int max);
int chess_turn();
int8_t chess_piece(int sq);
int chess_in_check(int color);
int chess_game_status(); // 0 sigue, 1 mate, 2 ahogado
int chess_history();

int chess_legal_moves(Move *out, int max);
bool chess_parse_move(const char *txt, Move *out);
void chess_make(Move m); // solo jugadas legales
void chess_unmake();

Move chess_search(unsigned long tiempo_ms, int max_depth = 0);
Move chess_random_move();
int chess_last_depth();
int chess_last_score();
uint64_t chess_hash();
Move chess_book_move();
int chess_book_size();
