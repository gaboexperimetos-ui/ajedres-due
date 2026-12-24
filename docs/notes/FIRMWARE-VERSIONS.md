# Versiones de firmware / SDK

Consultado el 2026-09-29. Verificar antes de fijar versiones en un proyecto.

## Tu placa: Arduino Due

| Dato | Valor |
|---|---|
| Microcontrolador | ATSAM3X8E (ARM Cortex-M3, 84 MHz) |
| Memoria flash | 512 KB |
| SRAM | 96 KB |
| EEPROM | no tiene |
| USB | SAM3X8E nativo + ATmega16U2 en Programming (NO usa CH340/FTDI) |
| Puerto serie | `/dev/ttyACM0` |
| Módulo kernel | `cdc_acm` |
| Bootloader | bossac en la ROM del SAM3X; no se toca por SPI |

Los dos conectores USB de la placa:

| Conector | VID:PID | Nombre USB | USB versión | Serie | Función |
|---|---|---|---|---|---|
| Programming | `2341:003d` | `Arduino Due Prog. Port` | 1.10 | `857333238393514022A2` | Carga firmware y pasa `Serial` (UART0 vía ATmega16U2) |
| Native | `2341:003e` | `Arduino Due` | 2.00 | (sin número) | Carga firmware y pasa `SerialUSB` |

Los dos programan y los dos dan `/dev/ttyACM0`. El Programming enruta la UART0
del SAM3X por el ATmega16U2, así que `Serial.print` sí llega al monitor; el
Native expone el USB del SAM3X como `SerialUSB`. El ejemplo elige la conectada.

Para flashear se usa `bossac`, no `avrdude`.

## Herramientas para la Due

| Herramienta | Versión instalada |
|---|---|
| **arduino-cli** | **1.6.1** en `~/.local/bin` |
| **arduino:sam** (core) | **1.6.12** |
| arm-none-eabi-gcc | 4.8.3 (dentro de `~/.arduino15`) |
| bossac | 1.6.1 (dentro de `~/.arduino15`) |

FQBN: `arduino:sam:arduino_due_x_dbg` (Programming) o
`arduino:sam:arduino_due_x` (Native).

## Referencia: otras plataformas

| Plataforma | Versión |
|---|---|
| Espressif | **ESP-IDF v6.1** es la rama `stable`; v6.0.3 el último parche de la 6.0 |
| ST STM32 | HAL por familia; aparece **HAL2**, nueva generación para U5/H5 |
| RP2040 | `pico-sdk` + `picotool` |

## Recomendación

Fijar siempre la versión exacta en el proyecto. No usar `stable` ni `master`
en un repositorio que deba compilar igual dentro de un año.
