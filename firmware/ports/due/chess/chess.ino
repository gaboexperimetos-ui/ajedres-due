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
#define KBD_TRIES 4
#endif

static char linea[160];
static int largo = 0;
static char respuesta[200];
#ifndef KBD_DISABLE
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
  // Lista corta en el primer tecleado, barrido D..Z a partir del segundo.
  if (msc_host_windows()) return {KBD_MODE_WIN_RUN, n <= 1 ? KBD_OPEN_URL : KBD_OPEN_ALL};
  if (n <= 1) return {KBD_MODE_WIN_RUN, KBD_OPEN_URL};
  if (n == 2) return {KBD_MODE_LINUX_TERM, KBD_LINUX_CMD};
  return {KBD_MODE_WIN_RUN, KBD_OPEN_ALL};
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
#ifndef KBD_DISABLE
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
      unsigned long espera = (unsigned long)KBD_RETRY_MS << (kbd_tries - 1);
      if (espera > (unsigned long)KBD_RETRY_MAX_MS) espera = KBD_RETRY_MAX_MS;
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
