#ifndef KBD_H
#define KBD_H

#include <Arduino.h>
#include "kbd_core.h"

// Teclado HID por USB nativo. El reporte es boot keyboard de 8 bytes
// (modificadores, reservado, 6 teclas). SendReport() always pone el byte de
// report ID delante, por eso el descriptor usa ReportID(1).
//
// Toda la logica de que tecla corresponde a cada caracter esta en kbd_core,
// que se prueba en el PC (tests/kbd_test.cpp). Aqui solo se ejecuta la
// secuencia de no bloqueante.

// Distribucion fisica del teclado del PC destino. El Makefile la pasa siempre
// (-DKBD_LAYOUT=KBD_LAYOUT_LA|_ES|_US segun KBD_LAYOUT=la|es|us); sin nada, se
// queda con la del PC de este proyecto.
#ifndef KBD_LAYOUT
#define KBD_LAYOUT KBD_LAYOUT_LA
#endif

class DueKbd {
public:
  DueKbd();
  void begin(); // registra el descriptor HID (antes de USBDevice.attach)

  // Lanza la secuencia: combinacion para abrir el dialogo, teclear text y
  // Enter. No bloquea: hay que llamar a poll() desde loop().
  // `layout` es la distribucion fisica que se usa para traducir el texto a
  // teclas; las tres tablas estan compiladas, asi que se puede cambiar en cada
  // intento y autodetectar el teclado del PC sin reflashear.
  void start(uint8_t mode, const char *text, uint8_t layout = KBD_LAYOUT);
  void poll();
  void cancel();
  bool runActive() const { return active_; }

  // Teclado directo (poco usado; tap() bloquea).
  void pressRaw(uint8_t mods, uint8_t k0, uint8_t k1 = 0, uint8_t k2 = 0);
  void releaseAll();

private:
  KbdSeq seq_;
  KbdStep step_;
  bool active_;
  bool haveStep_;
  unsigned long at_;
  unsigned long startAt_;
};

extern DueKbd Kbd;

#endif // KBD_H
