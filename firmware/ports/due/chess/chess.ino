#include "chess.h"
#include "protocol.h"
#include "kbd.h"
#include "msc.h"

// La Due solo es el motor: recibe ordenes por USB nativo (SerialUSB) y
// responde una linea. El tablero y los modos viven en la pagina web.
// Tambien expone una unidad FAT12 de solo lectura con la web y el lanzador.
// Tras montar la unidad emula un teclado HID para abrir el tablero: Win+R +
// ABRIR.CMD en Windows, Ctrl+Alt+T (o Alt+F2) + ABRIR.SH en Linux.
// KBD_DISABLE=1 lo desactiva.
// Consola: USB nativo si esta conectado; si no, la UART del puerto
// Programming (emuladores y monitor serie clasico).

#ifndef KBD_OPEN_URL
#define KBD_OPEN_URL "cmd /c for %d in (D E F G H I J K L M N O P Q R S T U V W X Y Z) do @if exist %d:\\abrir.cmd call %d:\\abrir.cmd"
#endif
// Linux: terminal (Ctrl+Alt+T) y, si no responde, dialogo de ejecutar (Alt+F2).
#ifndef KBD_LINUX_CMD
#define KBD_LINUX_CMD "sh /run/media/*/AJEDREZ/ABRIR.SH || sh /media/*/AJEDREZ/ABRIR.SH"
#endif
#ifndef KBD_LINUX_RUN
#define KBD_LINUX_RUN "sh -c \"sh /run/media/*/AJEDREZ/ABRIR.SH || sh /media/*/AJEDREZ/ABRIR.SH\""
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
// Si el primer tecleado no logra abrir el tablero, reintentar; cualquier
// comando recibido por el puerto (ping del servidor) confirma que abrio.
#ifndef KBD_RETRY_MS
#define KBD_RETRY_MS 20000
#endif
#ifndef KBD_TRIES
#define KBD_TRIES 3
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
#endif

unsigned long ahora_ms() { return millis(); }

Stream &consola() {
  return SerialUSB ? (Stream &)SerialUSB : (Stream &)Serial;
}

#ifndef KBD_DISABLE
static void kbdStart() {
  if (msc_host_windows()) {
    Kbd.startRun(KBD_OPEN_URL);
    consola().println("DBG kbd start win");
  } else if (kbd_tries > 1) {
    Kbd.startLinux(KBD_LINUX_RUN, true);
    consola().println("DBG kbd start linux alt-f2");
  } else {
    Kbd.startLinux(KBD_LINUX_CMD);
    consola().println("DBG kbd start linux term");
  }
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
        consola().println("ok");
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
  if (!kbd_disabled && msc_host_seen()) {
    if (!kbd_started) {
      if (millis() >= kbd_at) {
        if (!host_at) host_at = millis();
        if (millis() - host_at >= KBD_MOUNT_MS) {
          kbd_started = true;
          kbd_tries = 1;
          kbd_last = millis();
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
    Kbd.pollRun();
    if (!Kbd.runActive()) digitalWrite(13, LOW);
  }
#endif
}
