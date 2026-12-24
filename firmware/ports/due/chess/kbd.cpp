#include "kbd.h"
#include <HID.h>

// Reporte boot keyboard (sin LEDs): modificadores + reservado + 6 teclas.
static const uint8_t kbdReportDesc[] = {
  0x05, 0x01, 0x09, 0x06, 0xa1, 0x01,               // Generic Desktop > Keyboard, Collection
  0x85, 0x01,                                       //   Report ID (1)
  0x05, 0x07, 0x19, 0xe0, 0x29, 0xe7,               //   Keyboard Modifier 224..231
  0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08,   //   Logico 0..1, 1 bit x 8
  0x81, 0x02,                                       //   Input (Data,Var,Abs)
  0x75, 0x08, 0x95, 0x01, 0x81, 0x01,               //   8 bits constante (reservado)
  0x05, 0x07, 0x19, 0x00, 0x29, 0x65,               //   Teclas 0..101
  0x15, 0x00, 0x25, 0x65, 0x75, 0x08, 0x95, 0x06,   //   Logico 0..101, 6 teclas
  0x81, 0x00,                                       //   Input (Data,Arr,Abs)
  0xc0                                              // End Collection
};
static HIDSubDescriptor kbdDesc(kbdReportDesc, sizeof(kbdReportDesc));

static uint8_t rep[8]; // mods, reservado, k0..k5

DueKbd Kbd;

// Registro del descriptor antes de que el host pida la configuracion: main()
// corre antes de setup(), y aqui Kbd ya esta construido (esta definido arriba).
static const bool kbdReady = (Kbd.begin(), true);

DueKbd::DueKbd()
    : active_(false), haveStep_(false), at_(0), startAt_(0) {
  step_.kind = KBD_STEP_WAIT;
  step_.mods = 0;
  step_.usage = 0;
  step_.ms = 0;
}

void DueKbd::begin() {
  static bool done = false;
  if (done) return;
  done = true;
  HID_ &hid = HID();
  hid.AppendDescriptor(&kbdDesc);
}

void DueKbd::pressRaw(uint8_t mods, uint8_t k0, uint8_t k1, uint8_t k2) {
  rep[0] = mods;
  rep[1] = 0;
  rep[2] = k0;
  rep[3] = k1;
  rep[4] = k2;
  rep[5] = 0;
  rep[6] = 0;
  rep[7] = 0;
  HID().SendReport(1, rep, 8);
}

void DueKbd::releaseAll() {
  static const uint8_t idle[8] = {0, 0, 0, 0, 0, 0, 0, 0};
  HID().SendReport(1, idle, 8);
}

void DueKbd::start(uint8_t mode, const char *text, uint8_t layout) {
  begin(); // por si el arranque dinamico no llego a correr
  if (active_) return;
  kbd_seq_init(&seq_, layout, mode, text);
  haveStep_ = false;
  active_ = true;
  startAt_ = millis();
  at_ = startAt_;
}

void DueKbd::cancel() {
  if (!active_) return;
  releaseAll();
  active_ = false;
  haveStep_ = false;
}

// Bombee la secuencia paso a paso: la unidad MSC y el protocolo siguen
// respondiendo mientras se teclea.
void DueKbd::poll() {
  if (!active_) return;
  unsigned long now = millis();
  // Red de seguridad: si algo se colgo (host sin driver HID), no quedarse
  // teclando para siempre.
  if ((unsigned long)(now - startAt_) > 60000UL) {
    cancel();
    return;
  }
  if (haveStep_ && (long)(now - at_) < (long)step_.ms) return;

  if (!kbd_seq_next(&seq_, &step_)) {
    releaseAll();
    active_ = false;
    haveStep_ = false;
    return;
  }
  switch (step_.kind) {
    case KBD_STEP_PRESS:
      pressRaw(step_.mods, step_.usage);
      break;
    case KBD_STEP_RELEASE:
      releaseAll();
      break;
    default: // KBD_STEP_WAIT: solo dejar pasar el tiempo
      break;
  }
  haveStep_ = true;
  at_ = millis();
}
