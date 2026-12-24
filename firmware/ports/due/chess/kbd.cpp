#include "kbd.h"
#include <HID.h>

// Reporte boot keyboard (sin LEDs): modificadores + reservado + 6 teclas.
static const uint8_t kbdReportDesc[] = {
  0x05, 0x01, 0x09, 0x06, 0xa1, 0x01,             // Generic Desktop > Keyboard, Collection
  0x85, 0x01,                                     //   Report ID (1)
  0x05, 0x07, 0x19, 0xe0, 0x29, 0xe7,             //   Keyboard, UsageMin 224 .. UsageMax 231
  0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08,  //   Log 0..1, 8 bits x 8 -> modificadores
  0x81, 0x02,                                     //   Input (Data,Var,Abs)
  0x75, 0x08, 0x95, 0x01, 0x81, 0x01,             //   8 bits constant -> reservado
  0x05, 0x07, 0x19, 0x00, 0x29, 0x65,             //   Keyboard, UsageMin 0 .. UsageMax 101
  0x15, 0x00, 0x25, 0x65, 0x75, 0x08, 0x95, 0x06, //   Log 0..101, 6 teclas
  0x81, 0x00,                                     //   Input (Data,Arr,Abs)
  0xc0                                            // End Collection
};
static HIDSubDescriptor kbdDesc(kbdReportDesc, sizeof(kbdReportDesc));

static uint8_t rep[8]; // mods, reservado, k0..k5

DueKbd::DueKbd() {}

void DueKbd::begin() {
  static bool done = false;
  if (done) return;
  done = true;
  HID_& hid = HID();
  hid.AppendDescriptor(&kbdDesc);
}

// Registro antes de USBDevice.attach() (main corre antes de setup()).
static const bool kbdReady = (Kbd.begin(), true);

void DueKbd::pressRaw(uint8_t mods, uint8_t k0, uint8_t k1, uint8_t k2) {
  rep[0] = mods; rep[1] = 0; rep[2] = k0; rep[3] = k1; rep[4] = k2;
  rep[5] = 0; rep[6] = 0; rep[7] = 0;
  HID().SendReport(1, rep, 8);
}

void DueKbd::releaseAll() {
  rep[0] = 0; rep[1] = 0; rep[2] = 0; rep[3] = 0; rep[4] = 0;
  rep[5] = 0; rep[6] = 0; rep[7] = 0;
  HID().SendReport(1, rep, 8);
}

void DueKbd::tap(uint8_t mods, uint8_t key, uint16_t ms) {
  pressRaw(mods, key);
  delay(ms);
  releaseAll();
  delay(ms / 2);
}

void DueKbd::enter() {
  tap(0, 0x28, 60);
}

// Windows: Win+R, texto, Enter. Linux: Super+R en la mayoria de escritorios.
void DueKbd::openRun(const char* text) {
  tap(0x08, 0x15, 120);   // Win + r
  delay(400);
  typeStr(text, 70);
  delay(120);
  enter();
}

// Tabla US QWERTY o Spanish ISO segun KBD_LAYOUT_US (defecto Spanish).
// Los usages son fisicos: el SO los traduce con su distribucion.
// Lookup table for ASCII 0..127: high byte = HID usage, low byte = modifier (0, 0x02=Shift, 0x40=AltGr)
static const uint16_t charCodeTable[128] = {
  0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
  0x0000, 0x0000, 0x2800, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
  0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
  0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
  0x2c00, 0x1e02, 0x1f02, 0x2040, 0x2102, 0x2202, 0x2302, 0x2d00,
  0x2502, 0x2602, 0x3002, 0x3000, 0x3600, 0x3800, 0x3700, 0x2402,
  0x2700, 0x1e00, 0x1f00, 0x2000, 0x2100, 0x2200, 0x2300, 0x2400,
  0x2500, 0x2600, 0x3702, 0x3602, 0x6400, 0x2702, 0x6402, 0x2d02,
  0x1f40, 0x0402, 0x0502, 0x0602, 0x0702, 0x0802, 0x0902, 0x0a02,
  0x0b02, 0x0c02, 0x0d02, 0x0e02, 0x0f02, 0x1002, 0x1102, 0x1202,
  0x1302, 0x1402, 0x1502, 0x1602, 0x1702, 0x1802, 0x1902, 0x1a02,
  0x1b02, 0x1c02, 0x1d02, 0x2f40, 0x3540, 0x3040, 0x2f02, 0x3802,
  0x2f00, 0x0400, 0x0500, 0x0600, 0x0700, 0x0800, 0x0900, 0x0a00,
  0x0b00, 0x0c00, 0x0d00, 0x0e00, 0x0f00, 0x1000, 0x1100, 0x1200,
  0x1300, 0x1400, 0x1500, 0x1600, 0x1700, 0x1800, 0x1900, 0x1a00,
  0x1b00, 0x1c00, 0x1d00, 0x3440, 0x1e40, 0x3140, 0x2140, 0x0000,
};

static inline uint16_t charCode(char c) {
  unsigned char uc = (unsigned char)c;
  if (uc < 128) return charCodeTable[uc];
  return 0;
}

void DueKbd::startRun(const char* text) {
  if (runPhase) return;
  runText = text ? text : "";
  runPos = 0;
  runMode = 0;
  runPhase = 1;
  runAt = millis();
}

// Linux: abre terminal (Ctrl+Alt+T) o dialogo de ejecutar (Alt+F2) y teclea.
void DueKbd::startLinux(const char* text, bool altF2) {
  if (runPhase) return;
  runText = text ? text : "";
  runPos = 0;
  runMode = altF2 ? 2 : 1;
  runPhase = 1;
  runAt = millis();
}

bool DueKbd::runActive() const { return runPhase != 0; }

void DueKbd::cancel() {
  if (!runPhase) return;
  releaseAll();
  runPhase = 0;
}

// Secuencia no bloqueante: mantiene vivo el MSC mientras escribe.
void DueKbd::pollRun() {
  if (!runPhase) return;
  unsigned long now = millis();
  if ((long)(now - runAt) < 0) return;
  switch (runPhase) {
    case 1:
      if (runMode == 0) pressRaw(0x08, 0x15);        // Win+R
      else if (runMode == 1) pressRaw(0x05, 0x17);   // Ctrl+Alt+T
      else pressRaw(0x04, 0x3B);                     // Alt+F2
      runAt = now + 120;
      runPhase = 2;
      break;
    case 2:
      releaseAll();
      runAt = now + (runMode == 0 ? 400 : (runMode == 1 ? 2500 : 1500));
      runPhase = 3;
      break;
    case 3:
      while (runText[runPos] && !(runCode = charCode(runText[runPos]))) runPos++;
      if (!runText[runPos]) {
        runAt = now + 120;
        runPhase = 6;
        break;
      }
      pressRaw(runCode >> 8, runCode & 0xff);
      runAt = now + 40;
      runPhase = 4;
      break;
    case 4:
      releaseAll();
      runAt = now + 30;
      runPhase = 5;
      break;
    case 5:
      runPos++;
      runAt = now;
      runPhase = 3;
      break;
    case 6:
      pressRaw(0, 0x28);
      runAt = now + 60;
      runPhase = 7;
      break;
    case 7:
      releaseAll();
      runPhase = 0;
      break;
  }
}

void DueKbd::typeChar(char c) {
  uint16_t code = charCode(c);
  if (!code) return;
  uint8_t key = code >> 8;
  uint8_t mods = code & 0xff;
  tap(mods, key, 40);
}

void DueKbd::typeStr(const char* s, uint16_t ms) {
  while (*s) {
    typeChar(*s++);
    delay(ms > 40 ? ms - 40 : 10);
  }
}

DueKbd Kbd;
