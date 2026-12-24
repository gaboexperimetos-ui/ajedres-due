#ifndef KBD_H
#define KBD_H

#include <Arduino.h>

// Teclado HID por USB nativo. El reporte es boot keyboard de 8 bytes
// (modificadores, reservado, 6 teclas) sin report ID: SendReport(0,...)
// envia el byte 0 de id delante, asi que el descriptor usa ReportID(1).

class DueKbd {
public:
  DueKbd();
  void begin();              // registra descriptor HID (antes de USBDevice.attach)
  void pressRaw(uint8_t mods, uint8_t k0, uint8_t k1 = 0, uint8_t k2 = 0);
  void releaseAll();
  void tap(uint8_t mods, uint8_t key, uint16_t ms = 60);
  void typeChar(char c);
  void typeStr(const char* s, uint16_t ms = 70);
  void enter();
  void openRun(const char* text);
  void startRun(const char* text);
  void startLinux(const char* text, bool altF2 = false);
  void cancel();
  void pollRun();
  bool runActive() const;

private:
  const char* runText = nullptr;
  uint8_t runPos = 0;
  uint8_t runPhase = 0;
  uint8_t runMode = 0;
  unsigned long runAt = 0;
  uint16_t runCode = 0;
};

extern DueKbd Kbd;

#endif
