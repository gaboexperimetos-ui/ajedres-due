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
// Consola: USB nativo si esta conectado; si no, la UART del puerto
// Programming (emuladores y monitor serie clasico).

// Comandos que se teclean. Todos sus caracteres tienen que existir en la
// distribucion seleccionada (kbd_core); el test kbd_test lo comprueba.
// Sin "@" y sin "%d:\abrir.cmd" en minusculas: menos caracteres dependientes
// de la distribucion y mismo efecto (if exist no distingue mayusculas).
#ifndef KBD_OPEN_URL
#define KBD_OPEN_URL "cmd /c for %d in (D E F G H I J K L M N O P Q R S T U V W X Y Z) do if exist %d:\\ABRIR.CMD call %d:\\ABRIR.CMD"
#endif
// Linux: $USER en lugar de * deja de depender del "*" de la distribucion.
#ifndef KBD_LINUX_CMD
#define KBD_LINUX_CMD "sh /run/media/$USER/AJEDREZ/ABRIR.SH || sh /media/$USER/AJEDREZ/ABRIR.SH"
#endif
#ifndef KBD_LINUX_RUN
#define KBD_LINUX_RUN "sh -c \"" KBD_LINUX_CMD "\""
#endif
#ifndef KBD_LINUX_RETRY_MS
#define KBD_LINUX_RETRY_MS 15000
#endif
// -DKBD_DISABLE=1 quita el tecleado del todo.
#ifndef KBD_OPEN_AFTER_MS
#define KBD_OPEN_AFTER_MS 2000
#endif
// Windows en un PC limpio tarda varios segundos en asignar letra a la unidad.
#ifndef KBD_MOUNT_MS
#define KBD_MOUNT_MS 8000
#endif
// Si el primer tecleado no logro abrir el tablero, reintentar; cualquier
// comando recibido por el puerto (ping del servidor) confirma que abrio.
#ifndef KBD_RETRY_MS
#define KBD_RETRY_MS 20000
#endif
#ifndef KBD_TRIES
#define KBD_TRIES 4
#endif

static char linea[160];
static int largo = 0;
static char respuesta[200];
#ifndef KBD_DISABLE
static unsigned long kbd_at = 0;
static unsigned long host_at = 0;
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

#ifndef KBD_DISABLE
static const char *kbdLayoutName() {
  return KBD_LAYOUT == KBD_LAYOUT_US ? "us" : (KBD_LAYOUT == KBD_LAYOUT_ES ? "es" : "la");
}

// Estrategia del intento n. Si el PC no se reconocio como Windows se prueba
// primero la via de Windows (es lo que falla al prestar la placa) y despues la
// de Linux: teclear la secuencia del otro sistema no hace nada, asi que los
// intentos cruzados son inofensivos y cubren una deteccion fallida.
struct KbdTry {
  uint8_t mode;
  const char *text;
};

static KbdTry kbdPick(uint8_t n) {
  if (msc_host_windows()) return {KBD_MODE_WIN_RUN, KBD_OPEN_URL};
  if (n <= 1) return {KBD_MODE_WIN_RUN, KBD_OPEN_URL};
  if (n == 2) return {KBD_MODE_LINUX_TERM, KBD_LINUX_CMD};
  return {KBD_MODE_LINUX_RUN, KBD_LINUX_RUN};
}

static void kbdStart() {
  KbdTry t = kbdPick(kbd_tries);
  if (!kbd_can_type(KBD_LAYOUT, t.text)) {
    consola().println("ERR kbd layout: el comando tiene caracteres sin tecla");
    return;
  }
  Kbd.start(t.mode, t.text);
  if (t.mode == KBD_MODE_WIN_RUN) consola().println("DBG kbd win+run");
  else if (t.mode == KBD_MODE_LINUX_TERM) consola().println("DBG kbd linux term");
  else consola().println("DBG kbd linux alt-f2");
}
#endif

void setup() {
  Serial.begin(115200);
  SerialUSB.begin(115200);
  chess_reset();
  pinMode(13, OUTPUT);
#ifndef KBD_DISABLE
  kbd_at = millis() + KBD_OPEN_AFTER_MS;
#endif
}

void loop() {
  msc_poll();
  while (consola().available()) {
    char c = (char)consola().read();
    if (c == '\r') continue;
    if (c == '\n') {
      linea[largo] = 0;
#ifndef KBD_DISABLE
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
      if (largo && !strcmp(linea, "kbd info")) {
        consola().print("kbd layout ");
        consola().println(kbdLayoutName());
        consola().print("kbd host ");
        consola().println(msc_host_windows() ? "windows" : (msc_host_seen() ? "otro" : "sin host"));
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
#ifndef KBD_DISABLE
  if (!kbd_disabled && (msc_host_seen() || kbd_force)) {
    if (!kbd_started) {
      if (millis() >= kbd_at || kbd_force) {
        if (!host_at) host_at = millis();
        if (kbd_force || millis() - host_at >= KBD_MOUNT_MS) {
          kbd_started = true;
          kbd_tries = 1;
          kbd_last = millis();
          kbd_force = false;
          kbdStart();
        }
      }
    } else if (!kbd_acked && kbd_tries < KBD_TRIES && !Kbd.runActive() &&
               millis() - kbd_last >= (msc_host_windows() ? KBD_RETRY_MS : KBD_LINUX_RETRY_MS)) {
      kbd_tries++;
      kbd_last = millis();
      kbdStart();
      consola().println("DBG kbd retry");
    }
  }
  if (Kbd.runActive()) {
    digitalWrite(13, HIGH);
    Kbd.poll();
    if (!Kbd.runActive()) digitalWrite(13, LOW);
  }
#endif
}
