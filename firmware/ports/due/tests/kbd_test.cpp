// Prueba la logica pura del tecleado HID (kbd_core). Aqui es donde el firmware
// fallaba en Windows: los modificadores no seguian el bitmap HID (0x08 es la
// tecla Windows, no Control) y pressRaw() recibia (usage, mods) al reves, asi
// que la Due mandaba otra combinacion y basura en lugar de Win+R + comando.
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


// --- Los comandos que se teclean viven en chess.ino: se comprueba aqui, con las
// tablas reales, que son tecleables en las tres distribuciones y que caben en el
// presupuesto de pasos. Si alguien cambia KBD_OPEN_URL y anade un caracter sin
// tecla (por ejemplo una @ en layout US sin AltGr), esto lo pilla.
#include <string>

static bool readDefine(const char *path, const char *name, std::string *out) {
  FILE *f = std::fopen(path, "rb");
  if (!f) return false;
  std::string text;
  char buf[4096];
  size_t n;
  while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) text.append(buf, n);
  std::fclose(f);
  std::string needle = std::string("#define ") + name + " \"";
  size_t at = text.find(needle);
  if (at == std::string::npos) return false;
  size_t q = at + needle.size() - 1;  // la comilla de apertura
  std::string val;
  for (size_t i = q + 1; i < text.size(); i++) {
    char c = text[i];
    if (c == 13) continue;
    if (c == 10) break;
    if (c == '\\' && i + 1 < text.size() && (text[i + 1] == '"' || text[i + 1] == '\\')) {
      val.push_back(text[++i]);
      continue;
    }
    if (c == '"') break;
    val.push_back(c);
  }
  *out = val;
  return !val.empty();
}

// KBD_LINUX_RUN es una concatenacion de macros, no una cadena: se reconstruye.
static bool resolveText(const char *name, std::string *out) {
  if (!strcmp(name, "KBD_LINUX_RUN")) {
    std::string base;
    if (!readDefine("../chess/chess.ino", "KBD_LINUX_CMD", &base)) return false;
    *out = std::string("sh -c \"") + base + "\"";
    return true;
  }
  return readDefine("../chess/chess.ino", name, out);
}

// La escalera de intentos de chess.ino (kbdWin/kbdAny) es la que decide que
// distribucion se teclea en cada intento. Se valida aqui, con las tablas reales:
// cada entrada tiene que ser tecleable CON SU layout y caber en los pasos.
// kbd_plan_build es lo que decide que distribucion se teclea en cada intento.
// Se prueba aqui en vez de en el sketch: la rotacion relativa a KBD_LAYOUT y la
// eliminacion de duplicados al fijar una son logica pura.
static void checkPlanBuild() {
  static const char *cmdA = "AA";
  static const char *cmdB = "BB";
  const KbdTry rows[] = {
    {KBD_LAYOUT_LA, KBD_MODE_WIN_RUN, cmdA},
    {KBD_LAYOUT_US, KBD_MODE_WIN_RUN, cmdA},
    {KBD_LAYOUT_ES, KBD_MODE_WIN_RUN, cmdA},
    {KBD_LAYOUT_LA, KBD_MODE_WIN_RUN, cmdB},
    {KBD_LAYOUT_LA, KBD_MODE_LINUX_TERM, cmdA},
  };
  KbdTry plan[8];

  uint8_t n = kbd_plan_build(plan, 8, rows, 5, KBD_LAYOUT_LA, KBD_LAYOUT_COUNT);
  check("plan auto: 5 intentos", n == 5);
  check("auto la: primero la", plan[0].layout == KBD_LAYOUT_LA);
  check("auto la: segundo us", plan[1].layout == KBD_LAYOUT_US);
  check("auto la: tercero es", plan[2].layout == KBD_LAYOUT_ES);
  check("auto la: cuarto vuelve a la", plan[3].layout == KBD_LAYOUT_LA);
  check("auto la: quinto vuelve a la tambien", plan[4].layout == KBD_LAYOUT_LA);
  uint8_t vistos = 0;
  for (uint8_t i = 0; i < n; i++) vistos |= (uint8_t)(1u << plan[i].layout);
  check("auto cubre las 3 distribuciones", vistos == 0x07);

  n = kbd_plan_build(plan, 8, rows, 5, KBD_LAYOUT_US, KBD_LAYOUT_COUNT);
  check("auto us: primero us", plan[0].layout == KBD_LAYOUT_US);
  check("auto us: segundo la", plan[1].layout == KBD_LAYOUT_LA);
  check("auto us: tercero es", plan[2].layout == KBD_LAYOUT_ES);
  n = kbd_plan_build(plan, 8, rows, 5, KBD_LAYOUT_ES, KBD_LAYOUT_COUNT);
  check("auto es: primero es", plan[0].layout == KBD_LAYOUT_ES);
  check("auto es: segundo us", plan[1].layout == KBD_LAYOUT_US);
  check("auto es: tercero la", plan[2].layout == KBD_LAYOUT_LA);

  // Fijada una distribucion, las filas que solo se distinguian por el layout son
  // repetidas y hay que descartarlas: si no, se pierde medio minuto repitiendo lo
  // mismo en lugar de pasar al barrido de letras y a la otra via.
  n = kbd_plan_build(plan, 8, rows, 5, KBD_LAYOUT_LA, KBD_LAYOUT_ES);
  check("fijar es colapsa duplicados", n == 3);
  check("fijar es: todo es", plan[0].layout == KBD_LAYOUT_ES &&
                             plan[1].layout == KBD_LAYOUT_ES &&
                             plan[2].layout == KBD_LAYOUT_ES);
  check("fijar es conserva win+run", plan[0].mode == KBD_MODE_WIN_RUN && plan[0].text == cmdA);
  check("fijar es conserva el barrido", plan[1].mode == KBD_MODE_WIN_RUN && plan[1].text == cmdB);
  check("fijar es conserva linux", plan[2].mode == KBD_MODE_LINUX_TERM);

  // outMax se respeta.
  n = kbd_plan_build(plan, 2, rows, 5, KBD_LAYOUT_LA, KBD_LAYOUT_COUNT);
  check("outMax respetado", n == 2);
}

static void checkFirmwareLadder() {
  FILE *f = std::fopen("../chess/chess.ino", "rb");
  if (!f) {
    std::printf("FAIL no se abre ../chess/chess.ino\n");
    fails++;
    return;
  }
  std::string text;
  char buf[4096];
  size_t n;
  while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) text.append(buf, n);
  std::fclose(f);

  struct Row { uint8_t layout; uint8_t mode; char text[40]; };
  Row rows[16];
  uint8_t rowsN = 0;
  size_t at = 0;
  while ((at = text.find("{KBD_LAYOUT_", at)) != std::string::npos && rowsN < 16) {
    size_t end = text.find('}', at);
    if (end == std::string::npos) break;
    std::string row = text.substr(at + 1, end - at - 1);
    // separar por comas (el texto del comando es el ultimo campo)
    size_t c1 = row.find(',');
    size_t c2 = row.find(',', c1 + 1);
    if (c1 == std::string::npos || c2 == std::string::npos) { at = end; continue; }
    std::string lay = row.substr(0, c1);
    std::string mod = row.substr(c1 + 1, c2 - c1 - 1);
    std::string nam = row.substr(c2 + 1);
    auto trim = [](std::string &v) {
      size_t a = v.find_first_not_of(" \t\r\n");
      size_t b = v.find_last_not_of(" \t\r\n");
      v = (a == std::string::npos) ? std::string() : v.substr(a, b - a + 1);
    };
    trim(lay); trim(mod); trim(nam);
    if (lay.find("KBD_LAYOUT_LA") != std::string::npos) rows[rowsN].layout = KBD_LAYOUT_LA;
    else if (lay.find("KBD_LAYOUT_ES") != std::string::npos) rows[rowsN].layout = KBD_LAYOUT_ES;
    else if (lay.find("KBD_LAYOUT_US") != std::string::npos) rows[rowsN].layout = KBD_LAYOUT_US;
    else { at = end; continue; }
    if (mod.find("KBD_MODE_WIN_RUN") != std::string::npos) rows[rowsN].mode = KBD_MODE_WIN_RUN;
    else if (mod.find("KBD_MODE_LINUX_TERM") != std::string::npos) rows[rowsN].mode = KBD_MODE_LINUX_TERM;
    else if (mod.find("KBD_MODE_LINUX_RUN") != std::string::npos) rows[rowsN].mode = KBD_MODE_LINUX_RUN;
    else { at = end; continue; }
    std::strncpy(rows[rowsN].text, nam.c_str(), sizeof(rows[rowsN].text) - 1);
    rows[rowsN].text[sizeof(rows[rowsN].text) - 1] = 0;
    rowsN++;
    at = end;
  }
  char label[128];
  std::snprintf(label, sizeof(label), "la escalera tiene intentos (%u)", rowsN);
  check(label, rowsN >= 4);

  uint8_t winLayouts = 0;
  uint8_t linuxLayouts = 0;
  for (uint8_t i = 0; i < rowsN; i++) {
    std::string cmd;
    if (!resolveText(rows[i].text, &cmd)) {
      std::printf("FAIL %s no se resuelve (fila %u)\n", rows[i].text, i);
      fails++;
      continue;
    }
    std::snprintf(label, sizeof(label), "fila %u: %s con %s es tecleable", i, rows[i].text,
                  rows[i].layout == KBD_LAYOUT_US ? "us" : (rows[i].layout == KBD_LAYOUT_ES ? "es" : "la"));
    check(label, kbd_can_type(rows[i].layout, cmd.c_str()));
    std::snprintf(label, sizeof(label), "fila %u: cabe en los pasos", i);
    check(label, countSteps(rows[i].layout, rows[i].mode, cmd.c_str()) <= KBD_SEQ_MAX_STEPS);
    if (rows[i].mode == KBD_MODE_WIN_RUN) winLayouts |= (uint8_t)(1u << rows[i].layout);
    else linuxLayouts |= (uint8_t)(1u << rows[i].layout);
  }
  // La gracia del asunto: en Windows se prueban las tres distribuciones sin
  // reflashear. Si alguien recorta la escalera y deja una fuera, esto avisa.
  check("la escalera cubre los 3 layouts en Win+R", winLayouts == 0x07);
  check("la escalera cubre los 3 layouts en Linux", linuxLayouts == 0x07);
}

static void checkFirmwareCommands() {
  static const char *inWindows[] = {"KBD_OPEN_URL", "KBD_OPEN_ALL"};
  static const char *inLinux[] = {"KBD_LINUX_CMD"};
  const uint8_t layouts[] = {KBD_LAYOUT_LA, KBD_LAYOUT_ES, KBD_LAYOUT_US};
  const char *names[] = {"la", "es", "us"};
  for (size_t k = 0; k < sizeof(layouts) / sizeof(layouts[0]); k++) {
    uint8_t lay = layouts[k];
    for (size_t i = 0; i < sizeof(inWindows) / sizeof(inWindows[0]); i++) {
      std::string cmd;
      if (!readDefine("../chess/chess.ino", inWindows[i], &cmd)) {
        std::printf("FAIL no se encontro %s en chess.ino\n", inWindows[i]);
        fails++;
        continue;
      }
      char label[96];
      std::snprintf(label, sizeof(label), "%s se teclea en %s", inWindows[i], names[k]);
      check(label, kbd_can_type(lay, cmd.c_str()));
      std::snprintf(label, sizeof(label), "%s cabe en %s", inWindows[i], names[k]);
      check(label, countSteps(lay, KBD_MODE_WIN_RUN, cmd.c_str()) <= KBD_SEQ_MAX_STEPS);
    }
    for (size_t i = 0; i < sizeof(inLinux) / sizeof(inLinux[0]); i++) {
      std::string cmd;
      if (!readDefine("../chess/chess.ino", inLinux[i], &cmd)) {
        std::printf("FAIL no se encontro %s en chess.ino\n", inLinux[i]);
        fails++;
        continue;
      }
      char label[96];
      std::snprintf(label, sizeof(label), "%s se teclea en %s", inLinux[i], names[k]);
      check(label, kbd_can_type(lay, cmd.c_str()));
      check(label, countSteps(lay, KBD_MODE_LINUX_TERM, cmd.c_str()) <= KBD_SEQ_MAX_STEPS);
    }
  }
  std::string corto, largo;
  if (readDefine("../chess/chess.ino", "KBD_OPEN_URL", &corto) &&
      readDefine("../chess/chess.ino", "KBD_OPEN_ALL", &largo)) {
    check("el primer tecleado usa la lista corta de letras", corto.size() < largo.size());
  }
}

int main() {
  // -- modificadores segun la tabla de usos HID
  check("bitmap HID de modificadores",
        KBD_MOD_LCTRL == 0x01 && KBD_MOD_LSHIFT == 0x02 && KBD_MOD_LALT == 0x04 &&
        KBD_MOD_LGUI == 0x08 && KBD_MOD_RCTRL == 0x10 && KBD_MOD_RSHIFT == 0x20 &&
        KBD_MOD_RALT == 0x40 && KBD_MOD_RGUI == 0x80);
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
  check("5 en espanol sin shift", dgtEs.usage == 0x22 && dgtEs.mods == 0);
  KbdKey pctEs = kbd_key_for(KBD_LAYOUT_ES, '%');
  check("% en espanol con shift", pctEs.usage == 0x22 && pctEs.mods == KBD_MOD_LSHIFT);
  KbdKey parEs = kbd_key_for(KBD_LAYOUT_ES, '(');
  check("( en espanol con shift", parEs.usage == 0x25 && parEs.mods == KBD_MOD_LSHIFT);
  KbdKey slashEs = kbd_key_for(KBD_LAYOUT_ES, '/');
  check("/ en espanol con shift", slashEs.usage == 0x24 && slashEs.mods == KBD_MOD_LSHIFT);
  KbdKey bsLa = kbd_key_for(KBD_LAYOUT_LA, '\\');
  check("\\ en latino = AltGr + tecla de ?", bsLa.usage == 0x2D && bsLa.mods == KBD_MOD_RALT);
  KbdKey bsEs = kbd_key_for(KBD_LAYOUT_ES, '\\');
  check("\\ en espanol = AltGr + TLDE", bsEs.usage == 0x35 && bsEs.mods == KBD_MOD_RALT);
  KbdKey atLa = kbd_key_for(KBD_LAYOUT_LA, '@');
  check("@ en latino = AltGr + Q", atLa.usage == 0x14 && atLa.mods == KBD_MOD_RALT);
  KbdKey barLa = kbd_key_for(KBD_LAYOUT_LA, '|');
  check("| en latino = TLDE sin Shift", barLa.usage == 0x35 && barLa.mods == 0);
  KbdKey tildeLa = kbd_key_for(KBD_LAYOUT_LA, '~');
  check("~ en latino = AltGr + tecla +", tildeLa.usage == 0x30 && tildeLa.mods == KBD_MOD_RALT);
  KbdKey caretLa = kbd_key_for(KBD_LAYOUT_LA, '^');
  check("^ en latino = AltGr + AC11", caretLa.usage == 0x34 && caretLa.mods == KBD_MOD_RALT);
  KbdKey graveLa = kbd_key_for(KBD_LAYOUT_LA, '`');
  check("` en latino = AltGr + BKSL", graveLa.usage == 0x31 && graveLa.mods == KBD_MOD_RALT);
  KbdKey caretEs = kbd_key_for(KBD_LAYOUT_ES, '^');
  check("^ en espanol = Shift + AD11", caretEs.usage == 0x2F && caretEs.mods == KBD_MOD_LSHIFT);
  KbdKey graveEs = kbd_key_for(KBD_LAYOUT_ES, '`');
  check("` en espanol = AD11 sin Shift", graveEs.usage == 0x2F && graveEs.mods == 0);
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

  checkFirmwareCommands();
  checkPlanBuild();
  checkFirmwareLadder();

  if (fails) {
    std::printf("KBD: %d fallos\n", fails);
    return 1;
  }
  std::printf("Teclado HID OK\n");
  return 0;
}
