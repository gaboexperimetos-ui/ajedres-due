// Prueba la logica pura del tecleado HID (kbd_core). Aqui es donde el firmware
// fallaba en Windows: los modificadores estaban numerados mal (0x08 es Control
// derecho, no Windows) y pressRaw() recibia (usage, mods) al reves, asi que la
// Due mandaba Ctrl+R y basura en lugar de Win+R + el comando.
#include "../chess/kbd_core.h"
#include <cstdio>
#include <cstring>

static int fails = 0;

static void check(const char *name, bool ok) {
  if (!ok) {
    std::printf("FAIL %s\n", name);
    fails++;
  }
}

// Los comandos que teclea el firmware (deben coincidir con chess.ino).
static const char *kWin =
    "cmd /c for %d in (D E F G H I J K L M N O P Q R S T U V W X Y Z) do if "
    "exist %d:\\ABRIR.CMD call %d:\\ABRIR.CMD";
static const char *kLinuxTerm =
    "sh /run/media/$USER/AJEDREZ/ABRIR.SH || sh /media/$USER/AJEDREZ/ABRIR.SH";
static const char *kLinuxRun =
    "sh -c \"sh /run/media/$USER/AJEDREZ/ABRIR.SH || sh /media/$USER/AJEDREZ/"
    "ABRIR.SH\"";

static void stepOf(KbdStep *out, uint8_t layout, uint8_t mode, const char *text, int index) {
  KbdSeq s;
  kbd_seq_init(&s, layout, mode, text);
  for (int i = 0; i <= index; i++) {
    if (!kbd_seq_next(&s, out)) {
      out->kind = KBD_STEP_WAIT;
      out->mods = 0;
      out->usage = 0;
      out->ms = 0;
      return;
    }
  }
}

static int countSteps(uint8_t layout, uint8_t mode, const char *text) {
  KbdSeq s;
  kbd_seq_init(&s, layout, mode, text);
  KbdStep st;
  int n = 0;
  while (kbd_seq_next(&s, &st)) {
    n++;
    if (n > 4096) break;
  }
  return n;
}

int main() {
  // -- modificadores segun la tabla de usos HID
  KbdKey winR = kbd_combo_for(KBD_MODE_WIN_RUN);
  check("win+r usa tecla Windows", winR.mods == KBD_MOD_LGUI && winR.usage == KBD_KEY_R);
  KbdKey term = kbd_combo_for(KBD_MODE_LINUX_TERM);
  check("ctrl+alt+t", term.mods == (KBD_MOD_LCTRL | KBD_MOD_LALT) && term.usage == KBD_KEY_T);
  KbdKey run = kbd_combo_for(KBD_MODE_LINUX_RUN);
  check("alt+f2", run.mods == KBD_MOD_LALT && run.usage == KBD_KEY_F2);

  KbdKey a = kbd_key_for(KBD_LAYOUT_US, 'a');
  check("a = usage 0x04 sin shift", a.usage == 0x04 && a.mods == 0);
  KbdKey A = kbd_key_for(KBD_LAYOUT_US, 'A');
  check("A = usage 0x04 con shift", A.usage == 0x04 && A.mods == KBD_MOD_LSHIFT);
  KbdKey dgt = kbd_key_for(KBD_LAYOUT_US, '5');
  check("5 en US sin shift", dgt.usage == 0x22 && dgt.mods == 0);
  KbdKey dgtEs = kbd_key_for(KBD_LAYOUT_ES, '5');
  check("5 en espanol con shift", dgtEs.usage == 0x22 && dgtEs.mods == KBD_MOD_LSHIFT);
  KbdKey pctEs = kbd_key_for(KBD_LAYOUT_ES, '%');
  check("% en espanol sin shift", pctEs.usage == 0x22 && pctEs.mods == 0);
  KbdKey pctUs = kbd_key_for(KBD_LAYOUT_US, '%');
  check("% en US con shift", pctUs.usage == 0x22 && pctUs.mods == KBD_MOD_LSHIFT);
  KbdKey sep = kbd_key_for(KBD_LAYOUT_US, ':');
  check(": en US = shift+comilla", sep.usage == 0x33 && sep.mods == KBD_MOD_LSHIFT);
  KbdKey sepLa = kbd_key_for(KBD_LAYOUT_LA, ':');
  check(": en latino = shift+punto", sepLa.usage == 0x37 && sepLa.mods == KBD_MOD_LSHIFT);
  KbdKey altgr = kbd_key_for(KBD_LAYOUT_ES, '@');
  check("@ en espanol usa AltGr (right alt)", altgr.usage == 0x1F && altgr.mods == KBD_MOD_RALT);

  // -- los comandos deben ser tecleables en las tres distribuciones
  for (int layout = 0; layout < KBD_LAYOUT_COUNT; layout++) {
    check("comando windows tecleable", kbd_can_type((uint8_t)layout, kWin));
    check("comando linux terminal tecleable", kbd_can_type((uint8_t)layout, kLinuxTerm));
    check("comando linux ejecutar tecleable", kbd_can_type((uint8_t)layout, kLinuxRun));

    // Ningun paso puede quedarse sin tecla (usage 0) o con modificadores
    // imposibles; y la secuencia tiene que caber en el buffer del firmware.
    KbdSeq s;
    kbd_seq_init(&s, (uint8_t)layout, KBD_MODE_WIN_RUN, kWin);
    KbdStep st;
    int n = 0;
    bool bad = false;
    while (kbd_seq_next(&s, &st)) {
      if (st.kind == KBD_STEP_PRESS && st.usage == 0) bad = true;
      n++;
      if (n > 4096) break;
    }
    check("secuencia windows sin teclas vacias", !bad);
    check("secuencia windows cabe en el presupuesto", n > 0 && n <= KBD_SEQ_MAX_STEPS);
  }

  // -- la secuencia empieza por Win+R y termina con Enter
  KbdStep st0;
  stepOf(&st0, KBD_LAYOUT_LA, KBD_MODE_WIN_RUN, kWin, 0);
  check("paso 0 = Win+R", st0.kind == KBD_STEP_PRESS && st0.mods == KBD_MOD_LGUI && st0.usage == 0x15);
  KbdSeq s;
  kbd_seq_init(&s, KBD_LAYOUT_LA, KBD_MODE_WIN_RUN, kWin);
  KbdStep st = {}, last = {}, prev = {};
  while (kbd_seq_next(&s, &st)) {
    prev = last;
    last = st;
  }
  check("ultimo paso = soltar", last.kind == KBD_STEP_RELEASE);
  check("penultimo paso = Enter pulsado", prev.kind == KBD_STEP_PRESS && prev.usage == KBD_KEY_ENTER);

  KbdStep st2;
  stepOf(&st2, KBD_LAYOUT_LA, KBD_MODE_WIN_RUN, kWin, 2);
  check("paso 2 = c", st2.kind == KBD_STEP_PRESS && st2.usage == 0x06 && st2.mods == 0);

  // El paso de apertura del cuadro lleva su espera
  KbdStep st1;
  stepOf(&st1, KBD_LAYOUT_LA, KBD_MODE_WIN_RUN, kWin, 1);
  check("tras Win+R hay margen antes de teclear", st1.kind == KBD_STEP_RELEASE && st1.ms >= 300);

  check("pasos limitados en linux", countSteps(KBD_LAYOUT_LA, KBD_MODE_LINUX_TERM, kLinuxTerm) <= KBD_SEQ_MAX_STEPS);
  check("caracter no tecleable se detecta", !kbd_can_type(KBD_LAYOUT_US, "\x01"));

  if (fails) {
    std::printf("KBD: %d fallos\n", fails);
    return 1;
  }
  std::printf("Teclado HID OK\n");
  return 0;
}
