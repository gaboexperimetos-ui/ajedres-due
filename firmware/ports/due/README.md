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
nativo (`SerialUSB`) y responde. Unos 90 KB de flash y 51 KB de RAM (52 % de
la SRAM: tabla de transposicion de 2048 entradas con claves Zobrist aprovecha
el espacio libre).

El USB nativo es un dispositivo compuesto con tres funciones:

- **CDC** (`SerialUSB`): el protocolo de ajedrez.
- **HID**: teclado para abrir el tablero automaticamente (abajo).
- **MSC de solo lectura**: unidad FAT12 de 64 KB etiquetada `AJEDREZ` con
  `INDEX.HTM`, `APP.JS`, `STYLE.CSS`, `ICON.SVG`, `ABRIR.CMD`,
  `SERVIDOR.PS1`, `ABRIR.SH`, `SERVIDOR.PY` y `LEEME.TXT`. La imagen se
  genera en `chess/msc_image.h` con `tools/mkfat.py` al compilar; no se
  escribe en la unidad.

```bash
make chess-native        # compila con el FQBN del USB nativo
make chess-upload-native # lo sube (misma regla udev que abajo)
make check               # perft + protocolo + MSC + FAT12 en el PC
make desktop             # Linux: instala app, acceso directo y auto-apertura al conectar USB
```

En **Windows**, al conectar el USB nativo aparece la unidad `AJEDREZ` y la
Due pulsa **Win+R**, escribe el comando que busca `ABRIR.CMD` en `D:`..`Z:`
y lo ejecuta. Ese lanzador arranca un servidor PowerShell local en
`http://127.0.0.1:8123` (sin internet ni instalar nada) y abre Edge o Chrome
en modo app con un perfil propio (`%LOCALAPPDATA%\AjedrezDue`). El servidor
local abre el puerto COM de la Due y hace de puente HTTP para el protocolo,
asi que la web se conecta sola: no hay que pulsar nada ni elegir puerto. Si la
web se sirve sin ese lanzador (`make web` o GitHub Pages), usa Web Serial como
respaldo y la primera vez hay que pulsar **Conectar Due (USB)** y elegir el
puerto. La ventana de PowerShell
queda minimizada mientras sirve; se apaga sola tras 60 min sin peticiones (o al
cerrarla). La unidad es de solo lectura; no se puede copiar
nada a ella. Algun antivirus puede avisar de un USB que emula teclado y lanza
un script: el tecleado y el lanzador son visibles y solo deben usarse en
equipos propios o con permiso.

En **otro PC Linux** no hace falta instalar nada: la Due detecta que el host
no es Windows y teclea **Ctrl+Alt+T** (terminal) o, si no hay respuesta,
**Alt+F2** (dialogo de ejecutar) con
`sh /run/media/*/AJEDREZ/ABRIR.SH || sh /media/*/AJEDREZ/ABRIR.SH` (con
`sh -c "..."` en Alt+F2). El lanzador arranca `SERVIDOR.PY` (solo Python 3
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
= 2 s y `KBD_MOUNT_MS` = 8 s de margen). Detecta Windows si el host pidio el
descriptor de cadena Microsoft OS (`0xEE`) o si la secuencia de peticiones de
cadenas incluye `wLength` 4 (Windows lo pide siempre, aunque no repita `0xEE`);
Linux pide todas las cadenas con `wLength` `0xFF`. En Windows pulsa **Win+R**,
escribe
`KBD_OPEN_URL` y Enter. Si no, detecta Linux y pulsa **Ctrl+Alt+T**; si no
obtiene respuesta en `KBD_LINUX_RETRY_MS`, reintenta con **Alt+F2** y el
comando entre comillas. El tecleo es no bloqueante: el MSC y el protocolo
siguen respondiendo mientras escribe, y el LED 13 se enciende durante la
secuencia. Reintenta hasta `KBD_TRIES` veces (3) si el servidor no confirma
con un comando; usa la tabla Spanish ISO por defecto, compila con
`EXTRA=-DKBD_LAYOUT_US=1` para US.

El comando de Windows es
`cmd /c for %d in (D E F G H I J K L M N O P Q R S T U V W X Y Z) do @if exist %d:\abrir.cmd call %d:\abrir.cmd`.
El de Linux es
`sh /run/media/*/AJEDREZ/ABRIR.SH || sh /media/*/AJEDREZ/ABRIR.SH`
(y la variante `sh -c "..."` para Alt+F2). Para cambiarlos edita
`#define KBD_OPEN_URL`, `KBD_LINUX_CMD` o `KBD_LINUX_RUN` en
`chess/chess.ino` (las comillas no se pasan bien por `-D`). Para desactivar
el teclado del todo compila con `EXTRA=-DKBD_DISABLE=1`. En tu PC con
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

`st`: 0 sigue, 1 mate, 2 ahogado. `chk`: 1 si el lado que mueve esta en
jaque. Niveles 1..5: profundidad maxima 1/2/3/5/8 y tiempo 120/300/800/
1800/4000 ms. En la web: Humano vs Maquina, Maquina vs Maquina y Humano vs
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
