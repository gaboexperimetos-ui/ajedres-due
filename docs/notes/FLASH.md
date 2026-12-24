# Flashear la Due (Arduino Due, SAM3X8E)

Guía para dejar la placa lista desde tu PC Linux (CachyOS). Consultado el
2026-12-24 contra `boards.txt` del core `arduino:sam`.

## 0. Qué hay que saber antes de tocar nada

| Cosa | Valor |
|---|---|
| Conector que **necesita este firmware** | **Native** (el del lado del borde de la placa). Solo ahí aparecen CDC + teclado HID + unidad `AJEDREZ` |
| Conector Programming | `2341:003d`. Sirve para subir, y da puerto serie con `Serial.print`, pero **no** da unidad ni teclado |
| Native | `2341:003e`, sin número de serie (por eso en Windows se busca por VID:PID) |
| FQBN Programming | `arduino:sam:arduino_due_x_dbg` ← default del Makefile |
| FQBN Native | `arduino:sam:arduino_due_x` |
| Herramienta de subida | `bossac` (SAM-BA), **no** `avrdude` |
| Tamaño máximo | 524288 bytes de flash |

## 1. Prerrequisitos (una vez)

```bash
arduino-cli version                    # 1.6.1 en ~/.local/bin (ver FIRMWARE-VERSIONS.md)
arduino-cli core list | grep sam       # arduino:sam 1.6.12
sudo cp scripts/99-arduino-due.rules /etc/udev/rules.d/
sudo udevadm control --reload && sudo udevadm trigger --action=add --subsystem-match=tty
groups | grep -E 'dialout|uucp' || sudo usermod -aG dialout "$USER"   # tras esto, reentrar
```

La regla cubre también el bootloader SAM-BA (`03eb:6124`), que es lo que aparece
al reiniciar la placa para subir.

`make detect` enseña la placa conectada y los permisos del puerto. Si sale
`Permission denied`, no has reentrado en la sesión tras el `usermod`.

## 2. Elegir la distribución del teclado **antes** de compilar

El firmware teclea el comando de arranque con las teclas físicas de **un**
layout. Si no coincide con el teclado del PC destino, salen basura y no se abre
nada (la unidad y el tablero sí funcionan).

**Ya no hace falta saber qué teclado tiene el PC destino.** El binario lleva las
tres tablas compiladas y prueba `la`, `US` y `ES` hasta que el servidor confirma
por serie, así que un solo flasheo sirve para prestarlo. Al compilar solo se decide
**cuál se intenta primero**:

| Situación | Comando |
|---|---|
| defecto (`la` primero, luego `us`, luego `es`) | `make chess-upload-native` |
| sabido que el PC es US (acierta al primer intento) | `make chess-upload-native KBD_LAYOUT=us` |
| sin tecleado automático | `make chess-upload-native KBD_DISABLE=1` |
| con trazas por serie | `make chess-upload-native KBD_DEBUG=1` |

Y **sin reflashear**, desde `make monitor`: `kbd layout es` fija una distribución y
se salta la adivinanza, `kbd auto` la recupera, `kbd retry` relanza al momento y
`kbd info` dice qué se está probando y cuántos intentos distintos hay. `make check`
tipa y prueba los tres layouts, así que ninguno se rompe.

## 3. Subir

```bash
make check                     # todo en verde antes de flashear
make chess-upload-native       # con la placa por el USB NATIVO
```

`arduino-cli` hace el touch a 1200 bps, espera a SAM-BA, graba y resetea. Al
terminar, la placa vuelve como `2341:003e` con la unidad `AJEDREZ`.

Si prefieres subir **por el puerto de programacion** (o el nativo no responde):

```bash
make chess-upload              # FQBN arduino_due_x_dbg, conector Programming
```

Truco si la placa quedó colgada con un firmware malo: mantén pulsado el botón
**ROS32/ERR** ~2 s o puentea el jumper **JP3** (erase the jumper) para forzar
SAM-BA y vuelve a subir.

### Subida manual con bossac (sin arduino-cli)

```bash
make chess-native                                  # deja el binario en firmware/build/due/chess/
PORT=$(ls /dev/ttyACM* | head -1)
bossac -i -d -b "$PORT" -R -U firmware/build/due/chess/chess*.bin
```

`make chess-native` compila con `--output-dir`, asi que arduino-cli vuelca alli
`chess.ino.bin`, `chess.ino.elf` y `compiled.json` (el glob cubre el nombre que
use tu version).

`-R` resetea después de grabar. Si bossac no abre el puerto, la placa no está en
SAM-BA (`03eb:6124`): toca el reset o usa `make chess-upload-native`, que hace el
touch de 1200 bps por ti.

## 4. Comprobar que quedó bien

1. `lsusb | grep 2341` → `2341:003e` (Native).
2. Debe aparecer una unidad **`AJEDREZ`** montada: `ls /run/media/$USER/AJEDREZ`
   con `ABRIR.SH`, `ABRIR.CMD`, `INDEX.HTM`.
3. Consola serie: `make monitor` y escribe:
   - `ping` → `pong` (CDC y protocolo vivos)
   - `kbd info` → `kbd layout la|es|us`, `kbd host windows|otro|sin host`,
     `kbd tries N`, `kbd acked 0|1`
   - `kbd now` fuerza un tecleado; el **LED 13** se enciende mientras teclea.
4. `new` y `go 2` deben responder `best ...`.
5. En Windows no queda ninguna ventana que cuidar: PowerShell se lanza con
   `-WindowStyle Hidden`. Para parar el servidor antes de los 60 min, `PARAR.CMD`
   (mata el proceso por el pid de `%TEMP%\ajedrez-due.pid` y, si falta, por la
   linea de mando).

Sin `make desktop`, el tecleado dispara al conectar la placa; con `make desktop`
el servicio `ajedrez-due-watch` manda `kbd off` solo. Para no flashear con
`KBD_DISABLE=1` basta con escribir `kbd off` en la consola: es arranque en
caliente y se pierde al desconectar.

## 5. En un Windows prestado

1. Conectar por **Native**. Esperar a que aparezca la unidad `AJEDREZ`
   (en un PC limpio puede tardar; la Due reintenta 4 veces).
2. Si no se abre el tablero solo: abrir la unidad y ejecutar **`ABRIR.CMD`**
   (si SmartScreen avisa: *Más información* → *Ejecutar de todos modos*). Deja la
   ventana de PowerShell minimizada mientras juegas.
3. Si sigue sin abrir: `%TEMP%\ajedrez-due.log` dice qué puerto COM abrió y por
   qué falló. Y en la consola serie de la Due, `kbd info` dice si el host se
   reconoció como Windows.
4. Lo que más fallaba, el **layout**, ahora se prueba solo (`la`, `us`, `es`).
   Si aun así no abre, `kbd info` por serie dice en qué intento va la cosa y
   `kbd layout us` lo fija sin reflashear.

Detalle técnico de qué se corrigió para Windows: `WINDOWS-USB.md`.

## Cuanto ocupa en flash

`make size` (o `scripts/firmware-size.sh`) lee el `.elf` y desglosa:

| Pieza | Bytes | % de 512 KB |
|---|---|---|
| imagen FAT12 de la unidad (`chess/msc_image.h`) | 65 536 | 12,2 |
| libro de aperturas (829 × 8) | 6 632 | 1,2 |
| nucleo + USB + motor | ~44 000 | ~8,4 |
| **total** | **~115 000** | **~22** |

La mitad del gasto es la unidad `AJEDREZ`, que es lo que permite prestar la placa
sin instalar nada: son 64 KB de flash a cambio de no depender de que el otro PC
tenga python, .NET ni acceso a internet. Si alguna vez hace falta recuperar ese
espacio, la via es achicar la imagen (`IMAGE_SIZE` en `tools/mkfat.py` despues de
quitar peso de `web/app.js` y `SERVIDOR.PS1`), no quitar la unidad.

`chess/msc_image.h` se regenera solo al compilar; `make fat` lo fuerza, y el build
avisa del espacio libre dentro de la unidad (ahora ~3,5 KB).

## 6. Si algo del USB se comporta raro

- La enumeración cuelga con los endpoints en doble banco (4 KB de DPRAM):
  `msc.cpp` los fuerza a banco único con `static_assert`.
- `UDD_Send()` no tiene timeout en el core: si el host aborta la fase IN, el
  bucle se cuelga. `msc.cpp` usa `sendPacket()` con `MSC_SEND_TIMEOUT_MS`
  (`make chess EXTRA=-DMSC_SEND_TIMEOUT_MS=500` si quieres más margen).
- La unidad es de **solo lectura** y se genera en el build (`make fat`); nada se
  escribe en la placa.
