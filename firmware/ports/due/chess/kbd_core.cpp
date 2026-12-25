#include "kbd_core.h"
#include <string.h>

// Logica pura del tecleado HID. Las tablas se expresan como triples
// {caracter, usage, modificadores}: no hay posiciones que se puedan
// intercambiar (el bug que hacia que la Due mandara Ctrl+R en lugar de
// Win+R y basura en todos los demas caracteres).
//
// Usages HID de referencia: 0x04..0x1D = A..Z, 0x1E..0x26 = 1..9,
// 0x27 = 0, 0x28 = Enter, 0x2C = espacio, 0x2D = -, 0x2E = =, 0x2F = [,
// 0x30 = ], 0x31 = \ (US), 0x33 = ;, 0x34 = ', 0x35 = ` (ISO), 0x36 = ,,
// 0x37 = ., 0x38 = / (US), 0x3B = F2, 0x64 = tecla ISO junto a Shift izq.

#define SH KBD_MOD_LSHIFT
#define AG KBD_MOD_RALT // AltGr
#define CT KBD_MOD_LCTRL
#define AL KBD_MOD_LALT
#define GU KBD_MOD_LGUI // tecla Windows
#define NO KBD_MOD_NONE

namespace {

struct KbdSpec {
  char c;
  uint8_t usage;
  uint8_t mods;
};

// Espanol de Latinoamerica (Windows KBDLA / XKB "latam"): digitos sin Shift;
// # con Shift; @ = AltGr+Q, | = tecla TLDE directa y ~ = AltGr+tecla +.
const KbdSpec kLa[] = {
  {' ', 0x2C, NO},   {'!', 0x1E, SH},  {'"', 0x1F, SH},  {'#', 0x20, SH},
  {'$', 0x21, SH},   {'%', 0x22, SH},  {'&', 0x23, SH},  {'\'', 0x2D, NO},
  {'(', 0x25, SH},   {')', 0x26, SH},  {'*', 0x30, SH},  {'+', 0x30, NO},
  {',', 0x36, NO},   {'-', 0x38, NO},  {'.', 0x37, NO},  {'/', 0x24, SH},
  {':', 0x37, SH},   {';', 0x36, SH},  {'<', 0x64, NO},  {'=', 0x27, SH},
  {'>', 0x64, SH},   {'?', 0x2D, SH},  {'@', 0x14, AG},  {'[', 0x34, SH},
  {'\\', 0x2D, AG},  {']', 0x31, SH},  {'^', 0x34, AG},  {'_', 0x38, SH},
  {'`', 0x31, AG},   {'{', 0x34, NO},  {'|', 0x35, NO},  {'}', 0x31, NO},
  {'~', 0x30, AG},
};

// Espanol de Espana (Windows KBDSP / XKB "es" ISO): digitos sin Shift,
// simbolos con Shift o AltGr; \ = AltGr+TLDE y [ ] con AltGr.
const KbdSpec kEs[] = {
  {' ', 0x2C, NO},   {'!', 0x1E, SH},  {'"', 0x1F, SH},  {'#', 0x20, AG},
  {'$', 0x21, SH},   {'%', 0x22, SH},  {'&', 0x23, SH},  {'\'', 0x2D, NO},
  {'(', 0x25, SH},   {')', 0x26, SH},  {'*', 0x30, SH},  {'+', 0x30, NO},
  {',', 0x36, NO},   {'-', 0x38, NO},  {'.', 0x37, NO},  {'/', 0x24, SH},
  {':', 0x37, SH},   {';', 0x36, SH},  {'<', 0x64, NO},  {'=', 0x27, SH},
  {'>', 0x64, SH},   {'?', 0x2D, SH},  {'@', 0x1F, AG},  {'[', 0x2F, AG},
  {'\\', 0x35, AG},  {']', 0x30, AG},  {'^', 0x2F, SH},  {'_', 0x38, SH},
  {'`', 0x2F, NO},   {'{', 0x34, AG},  {'|', 0x1E, AG},  {'}', 0x31, AG},
  {'~', 0x21, AG},
};

// Ingles US (ANSI/ISO).
const KbdSpec kUs[] = {
  {' ', 0x2C, NO},   {'!', 0x1E, SH},  {'"', 0x34, SH},  {'#', 0x20, SH},
  {'$', 0x21, SH},   {'%', 0x22, SH},  {'&', 0x23, SH},  {'\'', 0x34, NO},
  {'(', 0x26, SH},   {')', 0x27, SH},  {'*', 0x25, SH},  {'+', 0x2E, SH},
  {',', 0x36, NO},   {'-', 0x2D, NO},  {'.', 0x37, NO},  {'/', 0x38, NO},
  {':', 0x33, SH},   {';', 0x33, NO},  {'<', 0x36, SH},  {'=', 0x2E, NO},
  {'>', 0x37, SH},   {'?', 0x38, SH},  {'@', 0x1F, SH},  {'[', 0x2F, NO},
  {'\\', 0x31, NO},  {']', 0x30, NO},  {'^', 0x23, NO},  {'_', 0x2D, SH},
  {'`', 0x35, NO},   {'{', 0x2F, SH},  {'|', 0x31, SH},  {'}', 0x30, SH},
  {'~', 0x35, SH},
};

const KbdSpec *const kSyms[KBD_LAYOUT_COUNT] = {kLa, kEs, kUs};
const uint8_t kSymCount[KBD_LAYOUT_COUNT] = {
  sizeof(kLa) / sizeof(KbdSpec), sizeof(kEs) / sizeof(KbdSpec),
  sizeof(kUs) / sizeof(KbdSpec)
};

uint8_t digit_usage(char c) {
  return c == '0' ? 0x27 : (uint8_t)(0x1D + (c - '0'));
}

} // namespace

KbdKey kbd_key_for(uint8_t layout, char c) {
  KbdKey out = {0, 0};
  if (layout >= KBD_LAYOUT_COUNT) layout = KBD_LAYOUT_LA;
  unsigned char uc = (unsigned char)c;
  if (uc >= 128) return out;

  // Letras: mismos usages fisicos en las tres distribuciones.
  if (uc >= 'a' && uc <= 'z') {
    out.usage = (uint8_t)(0x04 + (uc - 'a'));
    return out;
  }
  if (uc >= 'A' && uc <= 'Z') {
    out.usage = (uint8_t)(0x04 + (uc - 'A'));
    out.mods = SH;
    return out;
  }
  // Digitos: mismos usages en las tres distribuciones y sin Shift.
  if (uc >= '0' && uc <= '9') {
    out.usage = digit_usage((char)uc);
    out.mods = NO;
    return out;
  }

  const KbdSpec *tab = kSyms[layout];
  for (uint8_t i = 0; i < kSymCount[layout]; i++) {
    if ((unsigned char)tab[i].c == uc) {
      out.usage = tab[i].usage;
      out.mods = tab[i].mods;
      return out;
    }
  }
  return out;
}

KbdKey kbd_combo_for(uint8_t mode) {
  KbdKey out = {0, 0};
  switch (mode) {
    case KBD_MODE_WIN_RUN:
      out.usage = KBD_KEY_R;
      out.mods = GU;
      break;
    case KBD_MODE_LINUX_TERM:
      out.usage = KBD_KEY_T;
      out.mods = CT | AL;
      break;
    case KBD_MODE_LINUX_RUN:
      out.usage = KBD_KEY_F2;
      out.mods = AL;
      break;
    default:
      break;
  }
  return out;
}

bool kbd_can_type(uint8_t layout, const char *text) {
  if (!text) return true;
  for (const char *p = text; *p; p++) {
    unsigned char uc = (unsigned char)*p;
    if (uc == '\n' || uc == '\r' || uc == '\t') continue;
    if (uc < 32) return false;
    if (!kbd_key_for(layout, (char)uc).usage) return false;
  }
  return true;
}

// La mayoria de hosts necesita un margen entre abrir el dialogo y empezar a
// teclear; los margenes entre teclas cubren hosts lentos y el polling del
// endpoint de interrupcion.
#define SEQ_COMBO_PRESS_MS 30
#define SEQ_COMBO_OPEN_MS 700
#define SEQ_TERM_OPEN_MS 2500
#define SEQ_RUN_OPEN_MS 1500
#define SEQ_KEY_PRESS_MS 20
#define SEQ_KEY_GAP_MS 20
#define SEQ_ENTER_WAIT_MS 120
#define SEQ_ENTER_MS 60

void kbd_seq_init(KbdSeq *s, uint8_t layout, uint8_t mode, const char *text) {
  if (layout >= KBD_LAYOUT_COUNT) layout = KBD_LAYOUT_LA;
  if (mode >= KBD_MODE_COUNT) mode = KBD_MODE_WIN_RUN;
  s->layout = layout;
  s->mode = mode;
  s->phase = 0;
  s->pos = 0;
  s->text = text ? text : "";
}

static uint16_t open_delay(uint8_t mode) {
  switch (mode) {
    case KBD_MODE_LINUX_TERM:
      return SEQ_TERM_OPEN_MS;
    case KBD_MODE_LINUX_RUN:
      return SEQ_RUN_OPEN_MS;
    default:
      return SEQ_COMBO_OPEN_MS;
  }
}

bool kbd_seq_next(KbdSeq *s, KbdStep *out) {
  if (!s || !out) return false;
  switch (s->phase) {
    case 0: { // abrir el cuadro de ejecutar / la terminal
      KbdKey combo = kbd_combo_for(s->mode);
      out->kind = KBD_STEP_PRESS;
      out->mods = combo.mods;
      out->usage = combo.usage;
      out->ms = SEQ_COMBO_PRESS_MS;
      s->phase = 1;
      return true;
    }
    case 1:
      out->kind = KBD_STEP_RELEASE;
      out->mods = 0;
      out->usage = 0;
      out->ms = open_delay(s->mode);
      s->phase = 2;
      return true;
    case 2: { // teclear el comando
      const char *text = s->text;
      while (text[s->pos] && (unsigned char)text[s->pos] < 32) s->pos++;
      if (!text[s->pos]) {
        s->phase = 3;
        return kbd_seq_next(s, out);
      }
      KbdKey k = kbd_key_for(s->layout, text[s->pos]);
      if (!k.usage) { // no tecleable en esta distribucion: saltar
        s->pos++;
        return kbd_seq_next(s, out);
      }
      out->kind = KBD_STEP_PRESS;
      out->mods = k.mods;
      out->usage = k.usage;
      out->ms = SEQ_KEY_PRESS_MS;
      s->phase = 4;
      return true;
    }
    case 4:
      out->kind = KBD_STEP_RELEASE;
      out->mods = 0;
      out->usage = 0;
      out->ms = SEQ_KEY_GAP_MS;
      s->pos++;
      s->phase = 2;
      return true;
    case 3:
      out->kind = KBD_STEP_WAIT;
      out->mods = 0;
      out->usage = 0;
      out->ms = SEQ_ENTER_WAIT_MS;
      s->phase = 5;
      return true;
    case 5:
      out->kind = KBD_STEP_PRESS;
      out->mods = 0;
      out->usage = KBD_KEY_ENTER;
      out->ms = SEQ_ENTER_MS;
      s->phase = 6;
      return true;
    case 6:
      out->kind = KBD_STEP_RELEASE;
      out->mods = 0;
      out->usage = 0;
      out->ms = 0;
      s->phase = 7;
      return true;
    default:
      return false;
  }
}

uint8_t kbd_plan_build(KbdTry *out, uint8_t outMax, const KbdTry *rows, uint8_t rowsN,
                       uint8_t layoutPref, uint8_t pinLayout) {
  if (layoutPref >= KBD_LAYOUT_COUNT) layoutPref = KBD_LAYOUT_LA;

  // Orden de adivinanza: la distribucion con la que se compilo el binario
  // primero, despues US (la mas habitual al prestar la placa) y por ultimo la
  // que quede.
  uint8_t order[3];
  order[0] = layoutPref;
  uint8_t siguiente = (layoutPref == KBD_LAYOUT_US) ? KBD_LAYOUT_LA : KBD_LAYOUT_US;
  order[1] = siguiente;
  order[2] = (uint8_t)(KBD_LAYOUT_LA + KBD_LAYOUT_ES + KBD_LAYOUT_US - layoutPref - siguiente);

  // Las filas de la escalera estan etiquetadas con una distribucion de lectura;
  // lo que importa es el ORDEN en que aparecen, no cual: la primera fila probada
  // recibe order[0], la siguiente distribucion distinta order[1], etc. Con el
  // enum (LA=0, ES=1, US=2) usar el valor como indice barajaba los intentos.
  uint8_t mapA[3] = {0xFF, 0xFF, 0xFF};
  uint8_t usadas = 0;
  uint8_t made = 0;
  for (uint8_t i = 0; i < rowsN && made < outMax; i++) {
    KbdTry t = rows[i];
    uint8_t tag = t.layout;
    if (tag >= KBD_LAYOUT_COUNT) tag = KBD_LAYOUT_LA;
    if (pinLayout < KBD_LAYOUT_COUNT) {
      t.layout = pinLayout;
    } else {
      if (mapA[tag] == 0xFF) mapA[tag] = order[usadas < 3 ? usadas++ : 0];
      t.layout = mapA[tag];
    }
    bool dup = false;
    for (uint8_t j = 0; j < made && !dup; j++) {
      if (out[j].layout == t.layout && out[j].mode == t.mode &&
          ((out[j].text == t.text) || (out[j].text && t.text && !strcmp(out[j].text, t.text))))
        dup = true;
    }
    if (!dup) out[made++] = t;
  }
  return made;
}
