#pragma once

// Procesa una linea de comando del motor y escribe la respuesta (sin '\n').
// Devuelve true si hay respuesta. Usa SerialUSB en la Due y stdio en tests.
bool proto_handle(const char *line, char *out, int max_out);
