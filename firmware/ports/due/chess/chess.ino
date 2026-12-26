#include "chess.h"
#include "protocol.h"
#include "kbd.h"
#include "msc.h"

// La Due solo es el motor: recibe ordenes por USB nativo (SerialUSB) y
// responde una linea. El tablero y los modos viven en la pagina web.
// Tambien expone una unidad FAT12 de solo lectura con la web y el lanzador.
// Tras montar la unidad emula un teclado HID para abrir el tablero: Win+R +
// ABRIR.CMD en Windows, Ctrl+Alt+T (o Alt+F2) + ABRIR.SH en Linux.
// KBD_DISABLE=1 lo quita del todo.
#if !KBD_DISABLE
static const char *kbdName(uint8_t layout);
#endif

// Consola: USB nativo si esta conectado; si no, la UART del puerto
// Programming (emuladores y monitor serie clasico).

// Comandos que se teclean. Todos sus caracteres tienen que existir en la
// distribucion seleccionada (kbd_core); el test kbd_test lo comprueba.
// Sin "@" y sin "%d:\abrir.cmd" en minusculas: menos caracteres dependientes
// de la distribucion y mismo efecto (if exist no distingue mayusculas).
// Primer intento: las letras que Windows reparte casi siempre (D..I), la mitad
// de caracteres, asi que se teclea antes. El barrido completo queda para los
// reintentos, que es donde hace falta en PCs con unidades de red o memorias
// previas ocupando D.
#ifndef KBD_OPEN_URL
#define KBD_OPEN_URL "cmd /c for %d in (D E F G H I) do if exist %d:\\ABRIR.CMD call %d:\\ABRIR.CMD"
#endif
#ifndef KBD_OPEN_ALL
#define KBD_OPEN_ALL "cmd /c for %d in (D E F G H I J K L M N O P Q R S T U V W X Y Z) do if exist %d:\\ABRIR.CMD call %d:\\ABRIR.CMD"
#endif
// Linux: $USER en lugar de * deja de depender del "*" de la distribucion.
#ifndef KBD_LINUX_CMD
#define KBD_LINUX_CMD "sh /run/media/$USER/AJEDREZ/ABRIR.SH || sh /media/$USER/AJEDREZ/ABRIR.SH"
#endif
#ifndef KBD_LINUX_RUN
#define KBD_LINUX_RUN "sh -c \"" KBD_LINUX_CMD "\""
#endif
// Margen tras la primera lectura real de la imagen (el SO ya esta montando la
// unidad). Es la senal mas temprana que existe y cubre lo que tarda en
// asignarse la letra; antes se esperaba un fijo de 8 s a ciegas.
#ifndef KBD_MOUNT_MS
#define KBD_MOUNT_MS 1200
#endif
// Tope si el host nunca llega a leer la unidad (no la monto, o no la enumera):
// igual se teclea, porque la via manual sigue siendo ABRIR.CMD.
#ifndef KBD_MOUNT_MAX_MS
#define KBD_MOUNT_MAX_MS 9000
#endif
// Reintento con espera creciente: 6 s, 12 s, 20 s. Casi siempre el primer
// tecleado va justo con la letra de unidad, no falla por el layout.
#ifndef KBD_RETRY_MS
#define KBD_RETRY_MS 6000
#endif
#ifndef KBD_RETRY_MAX_MS
#define KBD_RETRY_MAX_MS 20000
#endif
#ifndef KBD_TRIES
#define KBD_TRIES 10
#endif
// Espera entre intentos mientras se esta adivinando la distribucion del teclado.
// Es corta a proposito: si el primer tecleado era del layout equivocado, no hace
// falta esperar 12 s para probar el siguiente.
#ifndef KBD_GUESS_MS
#define KBD_GUESS_MS 5000
#endif
// Cuantos intentos entran todavia en la fase de adivinanza de layout
// (3 layouts x 2 vias de Linux = 6).
#ifndef KBD_GUESS_TRIES
#define KBD_GUESS_TRIES 6
#endif

static char linea[160];
static int largo = 0;
static char respuesta[200];
#if !KBD_DISABLE
static unsigned long host_at = 0;
static unsigned long media_at = 0;
static unsigned long kbd_last = 0;
static uint8_t kbd_tries = 0;
static bool kbd_started = false;
static bool kbd_acked = false;
static bool kbd_disabled = false;
static bool kbd_force = false;
#endif

unsigned long ahora_ms() { return millis(); }

Stream &consola() {
  return SerialUSB ? (Stream &)SerialUSB : (Stream &)Serial;
}

#if !KBD_DISABLE
static const char *kbdLayoutName() { return kbdName(KBD_LAYOUT); }

// Estrategia del intento n. Cada distribucion que no acierta cuesta unos 3 s de
// teclas basura en pantalla, pero evita tener que reflashear segun el PC: las
// tablas la/us/es ya estan compiladas en kbd_core, asi que elegir una u otra en
// tiempo de ejecucion no cuesta flash.
// Host reconocido como Windows: solo Win+R, y las letras cortas con los tres
// layouts antes de perder un intento con el barrido D..Z.
static const KbdTry kbdWin[] = {
  {KBD_LAYOUT_LA, KBD_MODE_WIN_RUN, KBD_OPEN_URL},
  {KBD_LAYOUT_US, KBD_MODE_WIN_RUN, KBD_OPEN_URL},
  {KBD_LAYOUT_ES, KBD_MODE_WIN_RUN, KBD_OPEN_URL},
  {KBD_LAYOUT_LA, KBD_MODE_WIN_RUN, KBD_OPEN_ALL},
};

// Host sin reconocer (Linux: no pide el descriptor de cadena 0xEE): primero
// Linux en las tres distribuciones y las dos vias (terminal y Alt+F2), porque
// teclear el comando con el layout equivocado no ejecuta nada. Windows queda al
// final por si la deteccion fallase.
static const KbdTry kbdAny[] = {
  {KBD_LAYOUT_LA, KBD_MODE_LINUX_TERM, KBD_LINUX_CMD},
  {KBD_LAYOUT_US, KBD_MODE_LINUX_TERM, KBD_LINUX_CMD},
  {KBD_LAYOUT_ES, KBD_MODE_LINUX_TERM, KBD_LINUX_CMD},
  {KBD_LAYOUT_LA, KBD_MODE_LINUX_RUN, KBD_LINUX_RUN},
  {KBD_LAYOUT_US, KBD_MODE_LINUX_RUN, KBD_LINUX_RUN},
  {KBD_LAYOUT_ES, KBD_MODE_LINUX_RUN, KBD_LINUX_RUN},
  {KBD_LAYOUT_LA, KBD_MODE_WIN_RUN, KBD_OPEN_URL},
  {KBD_LAYOUT_US, KBD_MODE_WIN_RUN, KBD_OPEN_URL},
  {KBD_LAYOUT_ES, KBD_MODE_WIN_RUN, KBD_OPEN_URL},
  {KBD_LAYOUT_LA, KBD_MODE_WIN_RUN, KBD_OPEN_ALL},
};

#define KBD_WIN_N (uint8_t)(sizeof(kbdWin) / sizeof(kbdWin[0]))
#define KBD_ANY_N (uint8_t)(sizeof(kbdAny) / sizeof(kbdAny[0]))
#define KBD_PLAN_MAX (uint8_t)(KBD_ANY_N > KBD_WIN_N ? KBD_ANY_N : KBD_WIN_N)

static uint8_t kbdPin = KBD_LAYOUT_COUNT;  // COUNT = autodetectar
static KbdTry kbdPlan[KBD_PLAN_MAX];
static uint8_t kbdPlanN = 0;

// kbd_plan_build (en kbd_core, probado en kbd_test) reasigna los marcadores
// LA/US/ES de las filas segun la distribucion con la que se compilo el binario,
// que es la que hay que intentar primero, y queda repeticiones si se fijo una.
// Se reconstruye en cada intento: son seis filas, y asi no hay estado que
// sincronizar cuando cambia el host detectado o el fijado por consola.
static void kbdBuildPlan() {
  bool win = msc_host_windows();
  const KbdTry *rows = win ? kbdWin : kbdAny;
  uint8_t n = win ? KBD_WIN_N : KBD_ANY_N;
  kbdPlanN = kbd_plan_build(kbdPlan, KBD_PLAN_MAX, rows, n, KBD_LAYOUT, kbdPin);
}

static const char *kbdName(uint8_t layout) {
  return layout == KBD_LAYOUT_US ? "us" : (layout == KBD_LAYOUT_ES ? "es" : "la");
}

static void kbdStart() {
  kbdBuildPlan();
  if (!kbdPlanN) return;
  KbdTry t = kbdPlan[(uint8_t)((kbd_tries - 1) % kbdPlanN)];
  if (!kbd_can_type(t.layout, t.text)) {
    consola().println("ERR kbd layout: el comando tiene caracteres sin tecla");
    return;
  }
  Kbd.start(t.mode, t.text, t.layout);
  consola().print("DBG kbd ");
  consola().print(kbdName(t.layout));
  if (t.mode == KBD_MODE_WIN_RUN) consola().println(" win+run");
  else if (t.mode == KBD_MODE_LINUX_TERM) consola().println(" linux term");
  else consola().println(" linux alt-f2");
}
#endif

void setup() {
  Serial.begin(115200);
  SerialUSB.begin(115200);
  chess_reset();
  pinMode(13, OUTPUT);
}

void loop() {
  msc_poll();
  while (consola().available()) {
    char c = (char)consola().read();
    if (c == '\r') continue;
    if (c == '\n') {
      linea[largo] = 0;
#if !KBD_DISABLE
      // Un comando tras el tecleado confirma que el servidor abrio el puerto.
      if (largo && kbd_started) kbd_acked = true;
      if (largo && !strcmp(linea, "kbd off")) {
        kbd_disabled = true;
        Kbd.cancel();
        consola().println("ok kbd off");
        largo = 0;
        continue;
      }
      if (largo && !strcmp(linea, "kbd on")) {
        kbd_disabled = false;
        kbd_started = false;
        kbd_acked = false;
        kbd_tries = 0;
        kbd_force = true;
        consola().println("ok kbd on");
        largo = 0;
        continue;
      }
      if (largo && !strcmp(linea, "kbd now")) {
        if (!Kbd.runActive()) kbdStart();
        consola().println("ok kbd now");
        largo = 0;
        continue;
      }
      // Forzar un intento desde el principio (sirve tras cambiar de PC con la
      // placa ya conectada).
      if (largo && !strcmp(linea, "kbd retry")) {
        kbd_started = false;
        kbd_acked = false;
        kbd_tries = 0;
        kbd_force = true;
        consola().println("ok kbd retry");
        largo = 0;
        continue;
      }
      // Fijar la distribucion a mano salta la adivinanza: menos teclas basura
      // en pantalla cuando ya se sabe que teclado tiene el PC.
      if (largo && !strncmp(linea, "kbd layout ", 11)) {
        const char *w = linea + 11;
        uint8_t pin = KBD_LAYOUT_COUNT;
        if (!strcmp(w, "la")) pin = KBD_LAYOUT_LA;
        else if (!strcmp(w, "us")) pin = KBD_LAYOUT_US;
        else if (!strcmp(w, "es")) pin = KBD_LAYOUT_ES;
        if (pin == KBD_LAYOUT_COUNT) {
          consola().println("ERR kbd layout: la|es|us");
        } else {
          kbdPin = pin;
          kbd_started = false;
          kbd_acked = false;
          kbd_tries = 0;
          kbd_force = true;
          consola().print("ok kbd layout ");
          consola().println(kbdName(pin));
        }
        largo = 0;
        continue;
      }
      if (largo && !strcmp(linea, "kbd auto")) {
        kbdPin = KBD_LAYOUT_COUNT;
        kbd_started = false;
        kbd_acked = false;
        kbd_tries = 0;
        kbd_force = true;
        consola().println("ok kbd auto");
        largo = 0;
        continue;
      }
      if (largo && !strcmp(linea, "kbd info")) {
        consola().print("kbd layout ");
        consola().println(kbdLayoutName());  // la del binario, por si acaso
        kbdBuildPlan();
        consola().print("kbd guess ");
        consola().print(kbdPin == KBD_LAYOUT_COUNT ? "auto" : kbdName(kbdPin));
        consola().print(" intentos ");
        consola().println((unsigned int)kbdPlanN);
        consola().print("kbd host ");
        consola().println(msc_host_windows() ? "windows" : (msc_host_seen() ? "otro" : "sin host"));
        consola().print("kbd mount ");
        consola().println(media_at ? "leido" : "sin lectura");
        consola().print("kbd tries ");
        consola().println(kbd_tries);
        consola().print("kbd acked ");
        consola().println(kbd_acked ? 1 : 0);
        largo = 0;
        continue;
      }
#endif
      if (largo && proto_handle(linea, respuesta, sizeof(respuesta))) {
        consola().println(respuesta);
      }
      largo = 0;
    } else if (largo < (int)sizeof(linea) - 1) {
      linea[largo++] = c;
    }
  }
#if !KBD_DISABLE
  if (!kbd_disabled && (msc_host_seen() || kbd_force)) {
    if (!host_at) host_at = millis();
    if (!media_at && msc_media_read()) media_at = msc_media_at();
    if (!kbd_started) {
      // Dos disparadores: la unidad se esta montando (lo temprano y lo normal)
      // o paso el tope de enumeracion sin leer nada.
      bool montando = media_at && (unsigned long)(millis() - media_at) >= KBD_MOUNT_MS;
      bool agotado = (unsigned long)(millis() - host_at) >= KBD_MOUNT_MAX_MS;
      if (kbd_force || montando || agotado) {
        kbd_started = true;
        kbd_tries = 1;
        kbd_last = millis();
        kbd_force = false;
        kbdStart();
      }
    } else if (!kbd_acked && kbd_tries < KBD_TRIES && !Kbd.runActive()) {
      unsigned long espera;
      if (kbdPin == KBD_LAYOUT_COUNT && kbd_tries <= KBD_GUESS_TRIES) espera = KBD_GUESS_MS;
      else {
        espera = (unsigned long)KBD_RETRY_MS << (kbd_tries - KBD_GUESS_TRIES);
        if (espera > (unsigned long)KBD_RETRY_MAX_MS) espera = KBD_RETRY_MAX_MS;
      }
      if ((unsigned long)(millis() - kbd_last) >= espera) {
        kbd_tries++;
        kbd_last = millis();
        kbdStart();
        consola().println("DBG kbd retry");
      }
    }
  }
  if (Kbd.runActive()) {
    digitalWrite(13, HIGH);
    Kbd.poll();
    if (!Kbd.runActive()) digitalWrite(13, LOW);
  }
#endif
}
