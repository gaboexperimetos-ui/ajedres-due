# Proyectos

Estructura compartida para proyectos de microcontroladores (firmware).

## Árbol

```
Proyectos/
├── Makefile              atajos: detect, test, due, monitor, tree, clean
├── firmware/            Código de firmware
│   ├── core/            Lógica portable (independiente del chip)
│   ├── common/          Utilidades compartidas entre proyectos
│   ├── ports/           Adaptadores por microcontrolador
│   │   └── due/         Makefile + blink/ + chess/ (motor) + web/ + tests/
│   ├── apps/            Un proyecto por subcarpeta
│   │   └── plantilla/   Plantilla portable que corre en el PC
│   └── build/           Artefactos de compilación (ignorado por git)
├── hardware/            Documentación de placa
│   ├── datasheets/
│   ├── schematics/
│   └── mechanical/
├── tools/               Herramientas y toolchains locales
├── scripts/             Scripts de apoyo (build, flash, detección)
├── docs/
│   ├── notes/           Notas sueltas
│   └── decisions/       Decisiones de diseño (ADR)
└── ci/                  Configuración de integración continua
```

## Tu placa: Arduino Due

| | |
|---|---|
| Microcontrolador | ATSAM3X8E, ARM Cortex-M3 a 84 MHz |
| Memoria | 512 KB flash, 96 KB SRAM (sin EEPROM) |
| USB | SAM3X8E nativo + ATmega16U2 en el puerto Programming |
| Puerto | `/dev/ttyACM0` |
| I/O | 3.3 V (no tolerante a 5 V) |

Toolchain instalada: **arduino-cli 1.6.1** con el core **arduino:sam 1.6.12**
(ARM GCC 4.8.3 y bossac 1.6.1).

El USB de la Due lo gestiona el SAM3X8E, así que se flashea con `bossac` a
través de arduino-cli, no con `avrdude`.

La placa tiene dos conectores USB y los dos programan:

| Conector | VID:PID | Serie | Qué hace |
|---|---|---|---|
| Programming | `2341:003d` | `Serial` (UART0) | Programa y pasa `Serial` por el ATmega16U2 |
| Native | `2341:003e` | `SerialUSB` | Programa y pasa el USB nativo del SAM3X |

Los dos dan `/dev/ttyACM0`. El sketch de ejemplo usa el que esté conectado.
El FQBN cambia: `arduino_due_x_dbg` para Programming y `arduino_due_x` para
Native (el Makefile usa el primero por defecto).

```bash
make detect              # ver la placa y sus permisos
make due                 # compilar el blink (LED + monitor serie)
make due-upload          # subirlo a la Due
make chess-native        # compilar el motor de ajedrez (USB nativo)
make chess-upload-native # subir el motor por el USB nativo (MSC + HID + CDC)
make chess-book          # reentrenar por autojuego el libro de aperturas
make mock                # compila y tipa el firmware contra cabeceras simuladas
make check               # motor + MSC + teclado HID + Windows/FAT12 en el PC (sin placa)
make web                 # tablero web en http://localhost:8000
make desktop             # Linux: instala la app, el acceso directo y la auto-apertura USB
make monitor             # monitor serie a 115200
```

El motor de ajedrez ya no imprime el tablero: la Due solo responde comandos
por USB nativo (`SerialUSB`). El tablero y los modos (Humano vs Maquina,
Maquina vs Maquina y Humano vs Humano, 5 niveles) estan en
`firmware/ports/due/web/`. El USB nativo es compuesto: CDC (protocolo), HID
(teclado) y MSC de solo lectura. El MSC expone una unidad FAT12 `AJEDREZ` con
la web, los lanzadores de Windows (`ABRIR.CMD` + `SERVIDOR.PS1`) y Linux
(`ABRIR.SH` + `SERVIDOR.PY`) y `LEEME.TXT`. Al conectar la Due, el teclado HID
detecta el PC por las peticiones de descriptores USB (el descriptor Microsoft OS
`0xEE` o cadenas con `wLength=4` son Windows; Linux pide todas las cadenas con
`0xFF`); si la deteccion falla, los reintentos alternan las dos vias, porque
teclar la secuencia del otro sistema no hace nada. En Windows pulsa Win+R, busca
`ABRIR.CMD` de la letra `D:` a la `Z:` y lo ejecuta; el lanzador levanta un
servidor local en `127.0.0.1:8123` (PowerShell oculto, se apaga tras 60 min
sin peticiones, o ya con `PARAR.CMD`), reutiliza el servidor si ya habia uno y abre Edge/Chrome en modo
app con un perfil propio, sin internet ni instalar nada.
En Linux teclea Ctrl+Alt+T (o Alt+F2 como respaldo) con
`sh /run/media/$USER/AJEDREZ/ABRIR.SH || sh /media/$USER/AJEDREZ/ABRIR.SH`;
`SERVIDOR.PY` (Python 3 estandar) sirve la web y abre el navegador por defecto,
preguntando con polkit si hace falta permiso sobre `/dev/ttyACM0`. El servidor
local abre el puerto serie/COM de la Due y hace de puente HTTP, asi que la web
se conecta sola sin pulsar nada; Web Serial queda como respaldo si la web se
sirve sin el lanzador (`make web`, GitHub Pages) y entonces la primera vez hay
que autorizar el puerto.

El motor guarda en flash un pequeno libro de aperturas aprendido por
autojuego: `make chess-book` juega partidas motor contra motor desde varios
prefijos de apertura en el PC y regenera
`firmware/ports/due/chess/book_data.h`. El entrenamiento corre en el PC porque
la Due no reescribe su flash en caliente; el libro queda compilado en el
firmware. Los niveles 2, 3 y 4 usan el libro; el nivel 5 busca siempre a
tiempo completo y el nivel 1 sigue jugando al azar. Si una posicion no esta en
el libro, el motor busca normal. En partida declara tablas por ahogado
(estado 2), regla de 50 jugadas (estado 3) y repeticion triple (estado 4).

En Linux, `make desktop` deja la app **Ajedrez Due** en el escritorio/menu y
un servicio de usuario `ajedrez-due-watch`: en cuanto se conecta la Due por
el USB nativo (`2341:003e`), apaga el
tecleado HID del firmware (`kbd off`) y abre el tablero como ventana propia en
Chromium. El puerto Programming (`2341:003d`) no abre el tablero. En Windows la
unidad y el tecleado solo existen en el USB nativo.
Ya no hace falta recompilar con `KBD_DISABLE=1` para Linux: basta con escribir
`kbd off` en el monitor serie (`kbd on` lo reactiva, `kbd now` fuerza un intento y
`kbd info` dice layout, host detectado e intentos usados). Para el acceso al puerto sin sudo hace
falta la regla udev (`scripts/99-arduino-due.rules`).

### Prestar la placa a otra persona

En el PC prestado no hay que instalar nada: conecta la placa por el **USB
nativo** (el Programming solo da puerto serie). Aparece la unidad `AJEDREZ` y,
tras unos segundos, se abre el tablero. En Windows, si no se abre solo, abre la
unidad y ejecuta `ABRIR.CMD`. No queda ninguna ventana que cuidar: el servidor va
oculto y se apaga solo (o con `PARAR.CMD`). En Linux, si no se abre solo, abre una terminal y ejecuta
`sh /run/media/$USER/AJEDREZ/ABRIR.SH` (o `/media/$USER/AJEDREZ/`); si el
puerto no tiene permiso, el lanzador pide una vez la contraseña con polkit para
habilitar `/dev/ttyACM0`. La unidad trae `LEEME.TXT`. Hace falta una sesión de
escritorio iniciada (no sirve la pantalla de bloqueo).

El tecleado depende del **layout físico del teclado del PC**, pero ya no hay que
flashear uno por PC: el firmware lleva las tres tablas compiladas y **prueba la,
US y ES una detras de otra** hasta que el servidor confirma por serie. Cada
intento fallido son ~3 s de teclas raras en pantalla y se corta solo.

```bash
make chess-upload-native KBD_LAYOUT=us    # opcional: que US sea la primera
make chess-upload-native KBD_DISABLE=1    # sin tecleado automatico
```

Y sin recompilar, desde el monitor serie: `kbd layout us` fija una distribucion
(evita los intentos fallidos), `kbd auto` vuelve a la autodeteccion, `kbd retry`
relanza ahora mismo y `kbd info` dice que se esta probando.

Si aun asi no se abre, en Windows queda el registro `%TEMP%\ajedrez-due.log`
(que puerto COM abrio y por que fallo) y la via manual: abrir la unidad y
ejecutar `ABRIR.CMD`. Que se revisó y se corrigió para Windows esta anotado en
`docs/notes/WINDOWS-USB.md`. Pasos concretos de flasheo (conector,
FQBN, permisos, bossac a mano) en `docs/notes/FLASH.md`.

Acceso al puerto: tu usuario no está en `uucp`, así que la subida da
`Permission denied`. Instala la regla incluida (una vez, con sudo):

```bash
sudo cp scripts/99-arduino-due.rules /etc/udev/rules.d/
sudo udevadm control --reload && sudo udevadm trigger
```

O añade el grupo: `sudo usermod -aG uucp "$USER"` y vuelve a iniciar sesión.

## Toolchain del sistema

| Herramienta | Estado |
|---|---|
| gcc (host) | 16 — sirve para pruebas en PC |
| cmake | 4.4.3 |
| make | 4.4.1 |
| python | 3.14.7 |
| arduino-cli | 1.6.1 en `~/.local/bin` |
| core arduino:sam | 1.6.12 |
| arm-none-eabi-gcc | 4.8.3 (dentro de `~/.arduino15`) |
| bossac | 1.6.1 (dentro de `~/.arduino15`) |
| cdc_acm (kernel) | cargado, el puerto aparece bien |

Sistema: CachyOS (pacman).

## Compilar la plantilla en el PC (sin placa)

```bash
make -C firmware/apps/plantilla test
```

Compila y ejecuta un LED parpadeante simulado en la terminal.
