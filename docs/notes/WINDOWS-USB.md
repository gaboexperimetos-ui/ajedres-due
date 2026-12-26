# La Due en un PC con Windows (revision 2026-12-24)

Problema reportado: conectada a una PC con Windows **no hacia nada**; en el
Linux del proyecto funcionaba. Debajo, lo comprobado contra el core
`arduino:sam` y lo que se corrigio.

## Comprobado en el core (ArduinoCore-sam, master)

| Dato | Consecuencia |
|---|---|
| `USB_ENDPOINTS` = 7, `lastEp` = 4 tras el CDC | quedan 3 endpoints: HID (1) + MSC (2). `plug()` devuelve `false` en silencio si se pasa |
| `UDD_InitEndpoints()` hace `while(1);` si un endpoint no queda configurado | una configuracion imposible de DPRAM **cuelga `loop()` para siempre**: la placa deja de responder tambien por CDC y por teclado |
| DPRAM = 4 KB, `EP_TYPE_*` del core usan **doble banco** (`UOTGHS_DEVEPTCFG_EPBK_2_BANK`, bits 2..3) | CDC+HID+MSC en doble banco no caben; hay que forzar banco unico a mano |
| `UDD_Send()` espera `TXINI` sin limite | si el host aborta la fase IN (Windows lo hace al recuperar el BOT), `USBD_Send()` se queda bloqueado dentro de `loop()` |
| `USBD_SendDescriptor()` consulta primero `PluggableUSB().getDescriptor(setup)` | ahi se puede detectar Windows sin interferir con el core |
| indice de cadena `0xEE` no esta en la tabla del core -> `return false` | el endpoint de control se **stall** (no hay cuelgue) y Windows sigue enumerando: la peticion sirve como huella de Windows, no hay que contestarla |
| el USB nativo de la Due es `2341:003e` **sin numero de serie** | en Windows no se puede identificar la placa por serie: hay que hacerlo por VID:PID (`Win32_PnPEntity`) |

## Causas del fallo en Windows

1. **Fase de datos IN sin paquete de tamano cero (ZLP).** Cuando la longitud
   pedida era multiplo de 512, el firmware paraba de mandar sin cerrar la fase.
   Linux se guia por la longitud del CBW y no lo nota; Windows espera el ZLP
   para dar por terminada la lectura, la unidad no se montaba y `ABRIR.CMD`
   nunca existia.
2. **Endpoints MSC en doble banco.** Con el doble banco el presupuesto de DPRAM
   se pasa (~4,4 KB sobre 4 KB) y `UDD_InitEndpoints()` entra en `while(1)`:
   tablero congelado segun como enumerase el host. Ahora `msc.cpp` limpia los
   bits `EPBK` con `static_assert` que impiden tocar `EPDIR`, `EPSIZE`,
   `EPTYPE` y `ALLOC`.
3. **Envio bulk sin limite de espera.** Anadido `sendPacket()` con
   `MSC_SEND_TIMEOUT_MS` (250 ms): si el host desaparece se abandona el comando
   y el firmware sigue vivo.
4. **Combinaciones de teclas HID mal codificadas** en la via de arranque:
   `kbd.cpp` usaba su propio mapa de modificadores (`shift=1, ctrl=2, alt=4`)
   en lugar del bitmap HID real (`LSHIFT=0x02, LCTRL=0x01, LALT=0x04, LGUI=0x08`)
   y mandaba `0x3B` creyendo que era F2 (es F1). Win+R salia con la tecla
   Windows ignorada: el resultado era texto tipeado en la ventana activa, nada
   de cuadro Ejecutar. La logica esta ahora en `chess/kbd_core.cpp` y la prueban
   `tests/kbd_test.cpp`.
   Las tablas de layout se validaron despues contra Windows (`KBDLA`, `KBDSP`,
   `KBDUS` de kbdlayout.info) y XKB: `@` en LatAm es AltGr+Q (no AltGr+2),
   `|` en LatAm es la tecla TLDE directa (no AltGr+1), `~` en LatAm es
   AltGr+tecla `+` (no AltGr+4), y `\` en ES es AltGr+TLDE (no AltGr+`?`).
5. **MODE SENSE sin block descriptor y REPORT LUNS vacio.** Windows valida esas
   respuestas antes de montar; Linux es mucho mas tolerante. El tamano de bloque
   reportado tiene que coincidir con el BPB de la imagen (512) o el sistema de
   archivos se descarta.
6. **Ruta de unidad no confiable.** `ABRIR.CMD` se buscaba en una letra fija;
   ahora se barrer `D:`..`Z:` (`KBD_OPEN_URL`) y el lanzador se llama a si mismo
   con `%~dp0`, sin depender del PATH ni del directorio actual.

## Cambios alrededor de lo anterior

- `SERVIDOR.PS1`: **ASCII puro y CRLF** (sin BOM, Windows PowerShell 5.1 lee los
  `.ps1` con la pagina de codigo del sistema y un acento mal interpretado rompe
  el parseo), sonda de puerto con TCP crudo en lugar de `Invoke-WebRequest`
  (depende del motor de IE y del proxy del sistema), perfil de navegador propio
  en `%LOCALAPPDATA%\AjedrezDue`, reutilizacion de un servidor ya vivo, lista
  blanca de comandos identica a la de `SERVIDOR.PY` y cierre tras 60 min sin
  peticiones.
- **Auto-apertura en Linux por layout.** El plan para host desconocido (Linux no
  pide el descriptor de cadena `0xEE`) solo probaba `KBD_LINUX_CMD` con el
  layout LatAm; en un PC con layout US o ES el `/` o el `|` salian mal y el
  comando no ejecutaba nada. Ahora prueba las tres distribuciones con las dos
  vias (`Ctrl+Alt+T` y `Alt+F2`), y deja los intentos de Windows al final como
  respaldo por si fallase la deteccion.
- `tools/mkfat.py` valida la imagen antes de escribir el header (`validate_sources`
  y `validate_image`): BPB, geometria, cadenas, FAT espejo, cadenas de clusters,
  fechas DOS y que los archivos de Windows esten en ASCII/CRLF. Un build roto no
  llega a la placa.
- **Comandos SCSI de 6 y 16 bytes.** Faltaban `READ(6)` (0x08) y `READ(16)` (0x88)
  y el INQUIRY se declara SPC-2 (`scratch[2] = 0x04`): un host que eligiera esos
  formatos recibia *check condition*. Con `READ CAPACITY(16)` respondiendo, era una
  incoherencia del bot.
- **Cuándo teclear.** Antes: 2 s tras arrancar + 8 s fijos. Ahora se dispara con la
  **primera lectura real de la imagen** (`msc_media_read()`, mas 1,2 s para que la
  letra este asignada) y el tope de 9 s solo cubre el caso de host que no monta. El
  primer intento usa la lista corta `D..I` (la mitad de caracteres) y los reintentos
  el barrido `D..Z`, con esperas 6/12/20 s.
- **Nada que cuidar en Windows.** `ABRIR.CMD` lanza PowerShell con
  `-WindowStyle Hidden`: no queda la ventana minimizada que habia que no cerrar (y
  que alguien cerraba, dejando el tablero sin puente). `PARAR.CMD` lo detiene cuando
  se quiera, por el pid de `%TEMP%\ajedrez-due.pid` o por la linea de mando.
- **Medicion.** `SERVIDOR.PS1` apunta en el log cuanto tardo en servir y cuando llego
  la primera peticion; `make size` desglosa la flash (de ~22 %, 12,2 puntos son la
  imagen FAT12 incrustada).
- **El layout dejo de ser una decision de compilacion.** `kbd_core` tiene las tres
  tablas compiladas y `kbd_plan_build()` reasigna las filas de la escalera por orden
  de aparicion (la del binario primero, luego US, luego la que quede), asi que un PC
  con teclado US ya no necesita un flasheo distinto: se prueba en caliente. Fijar una
  distribucion (`kbd layout us`) reduce el plan a los intentos realmente distintos en
  lugar de repetir el mismo tres veces. En la primera version de este cambio el orden
  salia barajado porque se usaba el valor del enum (LA=0, ES=1, **US=2**) como indice
  de intento.
- `tests/windows_test.py`: paridad PS1 <-> PY <-> firmware <-> FAT12 (lista
  blanca, lanzadores, archivos servidos existentes, geometria SCSI vs BPB, ZLP).
- `make check` tipa el sketch y el teclado con las tres distribuciones
  (`KBD_LAYOUT=la|es|us`): la via de prestamo es `make chess-upload KBD_LAYOUT=us`
  y un fallo ahi solo se veia en el PC de otra persona. El flag viejo
  `-DKBD_LAYOUT_US=1` choca con los enumeradores del `enum KbdLayout`, asi que
  ahora `kbd_core.h` lo detecta y da un error con la forma correcta en vez de un
  error de sintaxis incomprensible.
- El tablero reintenta el puente HTTP en segundo plano, porque en Windows la
  pagina puede abrirse antes de que el servidor levante o de que Windows asigne
  la letra de unidad.

## Lo que sigue sin poder comprobar aqui

El firmware `ddf2873` ya esta flasheado en la Due por el puerto Programming y
responde por serie (`ping` -> `pong`, `kbd info` con layout `la`). Mover el cable
al **USB Native** (`2341:003e`) no requiere reflashear.
Falta la prueba en un Windows 10/11 real: enumeracion HID/MSC por el puerto
Native (el Programming solo da CDC con un ATmega16U2), montaje de la unidad
`AJEDREZ`, ejecucion de `ABRIR.CMD` y apertura del puente HTTP/COM. El firmware
actual compila y pasa `make check`, pero no hay evidencia en vivo de Windows.
