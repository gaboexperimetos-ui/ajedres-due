#ifndef KBD_CORE_H
#define KBD_CORE_H

#include <stdint.h>

// Logica pura del teclado HID: tablas de escaneo por distribucion y plan de
// la secuencia de teclas. Sin dependencias de Arduino para poder probarla en
// el PC (tests/kbd_test.cpp).
//
// Bitmap de modificadores (HID Usage Page 0x07, "Keyboard Modifier"):
// bit 0 = 0xE0 LeftCtrl, bit 1 = 0xE1 LeftShift, bit 2 = 0xE2 LeftAlt,
// bit 3 = 0xE3 LeftGui, bit 4 = 0xE4 RightCtrl, bit 5 = 0xE5 RightShift,
// bit 6 = 0xE6 RightAlt (AltGr), bit 7 = 0xE7 RightGui.
// Usar estas constantes, nunca literales.
#define KBD_MOD_NONE 0x00
#define KBD_MOD_LCTRL 0x01
#define KBD_MOD_LSHIFT 0x02
#define KBD_MOD_LALT 0x04
#define KBD_MOD_LGUI 0x08
#define KBD_MOD_RCTRL 0x10
#define KBD_MOD_RSHIFT 0x20
#define KBD_MOD_RALT 0x40 // AltGr
#define KBD_MOD_RGUI 0x80

// Usages HID de las teclas que usan las combinaciones.
#define KBD_KEY_R 0x15
#define KBD_KEY_T 0x17
#define KBD_KEY_F1 0x3A
#define KBD_KEY_F2 0x3B
#define KBD_KEY_ENTER 0x28
#define KBD_KEY_ESC 0x29

// Distribuciones fisicas. El defecto es latinoamericano (el PC del proyecto).
// OJO: KBD_LAYOUT_LA/ES/US son enumeradores, no macros. El flag antiguo
// -DKBD_LAYOUT_US=1 los convertia en macro y reventaba esta declaracion con un
// error sin sentido; se avisa aqui, que se entiende.
#if defined(KBD_LAYOUT_LA) || defined(KBD_LAYOUT_ES) || defined(KBD_LAYOUT_US)
#error "KBD_LAYOUT_LA/ES/US no se definen: usa -DKBD_LAYOUT=KBD_LAYOUT_US (o make chess KBD_LAYOUT=us)"
#endif
enum KbdLayout { KBD_LAYOUT_LA = 0, KBD_LAYOUT_ES = 1, KBD_LAYOUT_US = 2, KBD_LAYOUT_COUNT = 3 };

// Que dialogo se abre antes de teclear el comando.
enum KbdMode {
  KBD_MODE_WIN_RUN = 0,   // Win+R
  KBD_MODE_LINUX_TERM = 1, // Ctrl+Alt+T
  KBD_MODE_LINUX_RUN = 2,  // Alt+F2
  KBD_MODE_COUNT = 3
};

struct KbdKey {
  uint8_t usage; // 0 = el caracter no esta en esta distribucion
  uint8_t mods;
};

struct KbdStep {
  uint8_t kind; // KbdStepKind
  uint8_t mods;
  uint8_t usage;
  uint16_t ms; // espera despues de aplicar el paso
};

enum KbdStepKind { KBD_STEP_PRESS = 0, KBD_STEP_RELEASE = 1, KBD_STEP_WAIT = 2 };

// Uso maximo de pasos en una secuencia (comando mas largo: ~115 caracteres).
#define KBD_SEQ_MAX_STEPS 256

// Tecla fisica para un caracter, o {0,0} si la distribucion no lo tiene.
KbdKey kbd_key_for(uint8_t layout, char c);

// Combinacion que abre el Run/terminal segun el modo.
KbdKey kbd_combo_for(uint8_t mode);

// True si todos los caracteres imprimibles del texto son tecleables.
bool kbd_can_type(uint8_t layout, const char *text);

// Generador de la secuencia: hotkey -> espera -> texto -> Enter.
struct KbdSeq {
  uint8_t layout;
  uint8_t mode;
  uint16_t pos;
  uint8_t phase;
  const char *text;
};

void kbd_seq_init(KbdSeq *s, uint8_t layout, uint8_t mode, const char *text);

// Plan de arranque: una lista de intentos (layout + combinacion + comando).
// El layout de cada fila de entrada es solo una ETIQUETA: kbd_plan_build lo
// reasigna por orden de aparicion (la primera fila distribucion-probada recibe la
// del binario, la siguiente distinta la segunda, etc.). Tomar el valor del enum
// como indice barajaria los intentos, porque LA=0, ES=1 y US=2.
struct KbdTry {
  uint8_t layout;
  uint8_t mode;
  const char *text;
};

// out = filas reasignadas y sin duplicados. Devuelve cuantas hay (<= outMax).
// pinLayout != 0xFF fija esa distribucion para todos los intentos: al colapsar
// las filas de layout se eliminan duplicados, asi que se pasa antes al barrido
// de letras y a la otra via (Windows/Linux) en lugar de repetir lo mismo.
uint8_t kbd_plan_build(KbdTry *out, uint8_t outMax, const KbdTry *rows, uint8_t rowsN,
                       uint8_t layoutPref, uint8_t pinLayout);
// Escribe el siguiente paso en *out y avanza. Devuelve false al terminar.
bool kbd_seq_next(KbdSeq *s, KbdStep *out);

#endif // KBD_CORE_H
