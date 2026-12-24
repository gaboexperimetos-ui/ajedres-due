# Arduino Due (SAM3X8E)

Toolchain: `arduino-cli` + core `arduino:sam` 1.6.12.

## Datos

- CPU ARM Cortex-M3 `ATSAM3X8E` a 84 MHz.
- 512 KB flash, 96 KB SRAM. No tiene EEPROM.
- 54 pines digitales (12 PWM), 12 entradas analógicas, 2 DAC.
- I/O a **3.3 V**. No es tolerante a 5 V: no metas 5 V por un pin.
- LED integrado en el pin 13 (`LED_BUILTIN`).

## Los dos USB

| Conector | VID:PID | Serie | Programa |
|---|---|---|---|
| Programming | `2341:003d` | `Serial` (UART0 vía ATmega16U2) | sí, con `bossac` |
| Native | `2341:003e` | `SerialUSB` (USB del SAM3X) | sí, con `bossac` |

Los dos dan `/dev/ttyACM0`. El **Programming** sí pasa `Serial.print` al
monitor: va por el ATmega16U2 que hace de puente USB-serie. El **Native** pasa
`SerialUSB`. El sketch de ejemplo elige solo la que esté conectada.

## FQBN

| Conector | FQBN |
|---|---|
| Programming | `arduino:sam:arduino_due_x_dbg` |
| Native | `arduino:sam:arduino_due_x` |

## Comandos

Flasheo paso a paso (conector, FQBN, permisos, `bossac` a mano y verificacion):
`docs/notes/FLASH.md`.

```bash
make due          # compila blink/blink.ino
make due-upload   # compila y sube por /dev/ttyACM0
make monitor      # monitor serie a 115200
```

El ejemplo no necesita hardware extra: LED de la placa y comandos por el
monitor (`+`, `-`, `0`, `?`).

## Bot de ajedrez (chess/ + web/)

Motor propio sin librerias: reglas completas (enroque, al paso, promocion),
alfa-beta con quiescencia, tablas de piezas e iterative deepening. La Due
solo es el motor: no imprime el tablero por serie, recibe comandos por USB
nativo (`SerialUSB`) y responde. Unos 185 KB de flash (35 % de 512 KB) y
51 KB de RAM (52 % de la SRAM: tabla de transposicion de 2048 entradas con claves
Zobrist aprovecha el espacio libre). Del gasto de flash, 128 KB son literalmente la
unidad `AJEDREZ` (`chess/msc_image.h` incrusta la imagen FAT12 entera) y 6,6 KB el
libro de aperturas: el nucleo, el USB y el motor suman unos 44 KB. Se mide con
`make size`.

> La unidad `AJEDREZ` son archivos literales de `web/` metidos dentro del
> firmware. Si tocas `SERVIDOR.PS1`, `ABRIR.CMD` o `app.js` hay que regenerar la
> imagen y **volver a flashear**: `make fat && make chess-upload-native`.
> `mkfat.py` se niega a escribir una imagen que no cabe, asi que un `make fat` que
> pasa es que el disco esta sincronizado y tiene hueco.

El USB nativo es un dispositivo compuesto con tres funciones:

- **CDC** (`SerialUSB`): el protocolo de ajedrez.
- **HID**: teclado para abrir el tablero automaticamente (abajo).
- **MSC de solo lectura**: unidad FAT12 de 128 KB etiquetada `AJEDREZ` con
  `INDEX.HTM`, `APP.JS`, `STYLE.CSS`, `ICON.SVG`, `ABRIR.CMD`,
  `SERVIDOR.PS1`, `PARAR.CMD`, `ABRIR.SH`, `SERVIDOR.PY` y `LEEME.TXT`. La imagen se
  genera en `chess/msc_image.h` con `tools/mkfat.py` al compilar; no se
  escribe en la unidad.

Estos atajos se usan desde la raiz del proyecto (`boards.txt` del core
`arduino:sam` llama **Programming** a `arduino_due_x_dbg` y **Native** a
`arduino_due_x`; el default del Makefile es Programming):

```bash
make chess-upload-native # subir el firmware por el USB nativo  -> arduino_due_x
make chess-upload        # subirlo por el puerto de programacion -> arduino_due_x_dbg
make chess-native        # solo compilar, FQBN nativo
make check               # motor + MSC + teclado + FAT12 + lanzadores en el PC
make mock                # tipa el firmware contra cabeceras simuladas (sin placa)
make fat                 # regenera chess/msc_image.h y web/ajedrez.img
make desktop             # Linux: instala app, acceso directo y auto-apertura al conectar USB
```

Cambiar de conector solo cambia como entra el binario en la flash (bossac por
SAM-BA). El firmware resultante es el mismo y **las tres funciones USB (CDC +
HID + MSC) solo aparecen conectando el conector Native**; por el Programming hay
puerto serie pero ni unidad ni teclado.

Variables del firmware (afectan al binario): `KBD_LAYOUT=la|es|us` elige que
distribucion se **prueba primero** (las otras dos van detras), `KBD_DEBUG=1` trae
trazas por serie y `KBD_DISABLE=1` quita el tecleado. Ejemplo:
`make chess-upload KBD_LAYOUT=us`. En tiempo de ejecucion, `kbd layout us`.

En **Windows**, al conectar el USB nativo aparece la unidad `AJEDREZ` y la
Due pulsa **Win+R**, escribe el comando que busca `ABRIR.CMD` en `D:`..`Z:`
y lo ejecuta. Ese lanzador arranca un servidor PowerShell local en
`http://127.0.0.1:8123` (sin internet ni instalar nada) y abre Edge o Chrome
en modo app con un perfil propio (`%LOCALAPPDATA%\AjedrezDue`). El servidor
local abre el puerto COM de la Due y hace de puente HTTP para el protocolo,
asi que la web se conecta sola: no hay que pulsar nada ni elegir puerto. Si la
web se sirve sin ese lanzador (`make web` o GitHub Pages), usa Web Serial como
respaldo y la primera vez hay que pulsar **Conectar Due (USB)** y elegir el
puerto. PowerShell queda oculto (sin
ventana que cuidar) y el servidor se apaga solo tras 60 min sin peticiones, o ya
mismo ejecutando `PARAR.CMD` de la unidad. La unidad es de solo lectura; no se puede copiar
nada a ella. Algun antivirus puede avisar de un USB que emula teclado y lanza
un script: el tecleado y el lanzador son visibles y solo deben usarse en
equipos propios o con permiso.

En **otro PC Linux** no hace falta instalar nada: la Due detecta que el host
no es Windows y teclea **Ctrl+Alt+T** (terminal) o, si no hay respuesta,
**Alt+F2** (dialogo de ejecutar) con
`sh /run/media/$USER/AJEDREZ/ABRIR.SH || sh /media/$USER/AJEDREZ/ABRIR.SH` (con
`sh -c "..."` en Alt+F2). Se usa `$USER` y no `*` porque el asterisco cae en una
tecla distinta segun la distribucion. El lanzador arranca `SERVIDOR.PY` (solo Python 3
estandar) y abre el navegador por defecto en `127.0.0.1:8123`; la web se
conecta sola. Si el puerto no da permiso (CachyOS/Arch no meten al usuario en
`dialout`), el servidor lo detecta y pide una vez la contrasena con el dialogo
de polkit para habilitar `/dev/ttyACM0`; si se cancela, vuelve a preguntar al
pulsar **Conectar Due**. Alternativa manual: abre una terminal y ejecuta
`sh /run/media/$USER/AJEDREZ/ABRIR.SH`.

En **tu PC Linux**, `make desktop` instala **Ajedrez Due** y un servicio de usuario
(`ajedrez-due-watch.service`) que vigila los dos USB de la Due (`2341:003d`
Programming o `003e` Native): en cuanto la conectas, abre el tablero como
ventana propia (Chromium `--app`, sin barra del navegador), sirve la web en
`127.0.0.1:8123` y para el servidor al cerrar la ventana. En Windows solo
funciona el USB nativo. Alternativa manual: `make web` y abrir
`http://localhost:8000` en Chrome o Edge. El tablero y los controles viven en
la web; la Due solo recibe jugadas y devuelve la mejor. En otro PC Linux
tambien puedes copiar el repo, ejecutar `make desktop` y aplicar la regla
udev de abajo.

### Teclado HID al conectar

La Due espera a que el PC empiece a leer la unidad MSC (`KBD_OPEN_AFTER_MS`
= 2 s y `KBD_MOUNT_MS` = 8 s de margen, porque en un Windows limpio la letra de
unidad tarda). Detecta Windows si el host pidio el descriptor de cadena
Microsoft OS (`0xEE`) o si la secuencia de peticiones de cadenas incluye
`wLength` 4 (Windows lo pide siempre, aunque no repita `0xEE`); Linux pide todas
las cadenas con `wLength` `0xFF`. Si la deteccion falla no pasa nada: los
reintentos alternan la via de Windows y la de Linux, y teclear la secuencia del
otro sistema no hace nada.

En Windows pulsa **Win+R** (Win = modificador `0x40`, `R` = usage `0x15`),
teclea `KBD_OPEN_URL` y Enter. En Linux pulsa **Ctrl+Alt+T** (`T` = `0x17` con
`LCTRL|LALT`); si no hay respuesta en `KBD_LINUX_RETRY_MS` reintenta con
**Alt+F2** (`F2` = `0x3C`; `0x3B` es F1) y el comando entre comillas. El tecleo
es no bloqueante: el MSC y el protocolo siguen respondiendo mientras escribe, y
el LED 13 se enciende durante la secuencia. Reintenta hasta `KBD_TRIES` (4)
veces si ningun comando confirma que el servidor abrio el puerto.

La tabla de escaneo completa esta en `chess/kbd_core.cpp`, sin dependencias de
Arduino y probada en `tests/kbd_test.cpp`: `la` (latinoamericano, defecto), `es`
(Espana ISO) y `us`. Las tres van compiladas en el binario y `kbd_plan_build()`
decide el **orden de intento**: primero la con la que se compilo
(`KBD_LAYOUT=us`), luego `us` (lo mas habitual al prestar) y por ultimo la que
quede. Un PC con otro teclado ya no exige reflashear: se prueba solo, a costa de
~3 s de teclas raras en pantalla cuando falla. Si se sabe cual es, `kbd layout us`
lo fija y se salta la adivinanza (`kbd auto` la recupera, `kbd retry` relanza y
`kbd info` dice que se esta probando). Antes de cada intento, `kbd_can_type()`
descarta las secuencias con caracteres que no tienen tecla en esa distribucion.

Los comandos se editan en `chess/chess.ino` (las comillas no se pasan bien por
`-D`): Windows usa
`cmd /c for %d in (D E ... Z) do if exist %d:\ABRIR.CMD call %d:\ABRIR.CMD` y
Linux `sh /run/media/$USER/AJEDREZ/ABRIR.SH || sh /media/$USER/AJEDREZ/ABRIR.SH`.
Hay tambien consola por serie, sin reflashear: `kbd off` apaga el tecleado,
`kbd on` lo reactiva y fuerza un intento, `kbd now` lanza uno al momento y
`kbd info` dice layout, host detectado, intentos y si hubo confirmacion. En tu PC con
`make desktop`, `usb-watch.sh` envia `kbd off` al firmware en cuanto detecta
la Due para que no se teclee; en otro Linux no hay servicio y se usa la
secuencia HID de Linux. Aviso: la Due escribira esas teclas al conectarla; es
el comportamiento pedido, pero no la conectes a equipos que no sepas que lo
aceptan.

### Protocolo (lineas de texto)

| Comando | Respuesta |
|---|---|
| `new` | `pos <st> <chk> <FEN>` |
| `fen <FEN>` | `pos <st> <chk> <FEN>` |
| `legal <casilla>` | `moves <casilla> <destino>...` |
| `move <uci>` | `ok <uci> <st> <chk> <FEN>` |
| `go <nivel>` | `best <uci> <st> <chk> <FEN>` |
| `ping` | `pong` |

`st`: 0 sigue, 1 mate, 2 ahogado, 3 tablas por 50 jugadas, 4 tablas por
repeticion triple. `chk`: 1 si el lado que mueve esta en jaque. Niveles 1..5:
profundidad maxima 0/2/3/5/64 (0 = sin limite, solo manda el tiempo) y tiempo
300/800/1800/12000 ms desde el nivel 2; el 1 juega casi al azar y el 5 busca a
tiempo completo sin consultar el libro. En la web: Humano vs Maquina, Maquina vs Maquina y Humano vs
Humano, con seleccion por clicks, resaltado de jugadas legales, giro,
deshacer y promocion automatica a dama.

### Permisos del puerto

La regla incluida deja `/dev/ttyACM0` en `root:dialout` (`0660`) y cubre
tambien el bootloader SAM-BA (`03eb:6124`) que aparece al subir por USB
nativo. `gabo` ya esta en `dialout`; si tu usuario no lo esta, añadelo con
`sudo usermod -aG dialout "$USER"` y vuelve a iniciar sesion.

```bash
sudo cp scripts/99-arduino-due.rules /etc/udev/rules.d/
sudo udevadm control --reload && sudo udevadm trigger --action=add --subsystem-match=tty
```

Temporal hasta desconectar la placa: `sudo chmod a+rw /dev/ttyACM0`.

En CachyOS/Arch recien instalado el usuario no esta en `dialout`/`uucp` y no
hay regla para la Due, asi que `/dev/ttyACM0` puede quedar sin permiso. El
lanzador portable `SERVIDOR.PY` lo detecta y pide `pkexec chmod a+rw` una vez
por conexion (o al reintentar). Para evitarlo en un PC propio, instala la
regla o anade el grupo: `sudo usermod -aG dialout "$USER"` y vuelve a iniciar
sesion.
