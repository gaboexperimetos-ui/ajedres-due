#!/usr/bin/env bash
# Cuanto ocupa el firmware de la Due en flash (512 * 1024 = 524288 bytes) y en
# SRAM (96 KiB),
# con el desglose de lo que se sabe sin compilar.
#
#   scripts/firmware-size.sh [ruta/al/chess.ino.elf]
#
# Sin argumento busca el .elf del ultimo make chess / make chess-native.
set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
FLASH=$((512 * 1024))
SRAM=$((96 * 1024))
IMG=$((128 * 1024))
BOOK=$((829 * 8))

elf=""
if [ $# -ge 1 ]; then
  elf="$1"
else
  elf=$(find "$ROOT/firmware/build/due" -name '*.elf' -newer "$ROOT/firmware/ports/due/chess/chess.ino" 2>/dev/null | sort | tail -1 || true)
  [ -n "$elf" ] || elf=$(find "$ROOT/firmware/build/due" -name '*.elf' 2>/dev/null | sort | tail -1 || true)
fi

if [ -z "$elf" ] || [ ! -f "$elf" ]; then
  echo "Aun no hay .elf compilado. Haz:"
  echo "  make chess-native        # o make chess"
  echo
  echo "Presupuesto fijo (lo que se sabe sin compilar):"
  awk -v I="$IMG" -v B="$BOOK" -v F="$FLASH" 'BEGIN {
    printf "  imagen FAT12 de la unidad MSC   %6d B  (%4.1f %% de flash)\n", I, I * 100 / F
    printf "  libro de aperturas (829 x 8)    %6d B  (%4.1f %% de flash)\n", B, B * 100 / F
    printf "  solo esos dos datos ya suman    %6d B  (%4.1f %% de flash)\n", I + B, (I + B) * 100 / F
  }'
  exit 1
fi

SIZE_TOOL=arm-none-eabi-size
command -v "$SIZE_TOOL" >/dev/null 2>&1 || SIZE_TOOL=size
command -v "$SIZE_TOOL" >/dev/null 2>&1 || { echo "falta 'size' (binutils)"; exit 1; }

echo "Firmware: $elf"
echo
"$SIZE_TOOL" -A "$elf" | sed -n '2,40p'
echo

# text+data van a flash (data tiene ademas una copia en ROM); data+bss a RAM.
read -r flash ram <<<"$("$SIZE_TOOL" -A "$elf" | awk '
  $1==".text" {t=$2} $1==".data" {d=$2} $1==".bss" {b=$2}
  END {printf "%d %d", t+d, d+b}')"

if [ "${flash:-0}" -eq 0 ]; then
  echo "No se reconocieron las secciones .text/.data/.bss (que core es ese?)."
  exit 1
fi

awk -v f="$flash" -v r="$ram" -v F="$FLASH" -v S="$SRAM" -v I="$IMG" -v B="$BOOK" 'BEGIN {
  printf "flash  %7d B de %d  (%.1f %%)\n", f, F, f * 100 / F
  if (f >= I + B) {
    printf "  - imagen FAT12 (chess/msc_image.h) %6d B  -> %.1f puntos de los %.1f\n", I, I * 100 / F, f * 100 / F
    printf "  - libro de aperturas               %6d B  -> %.1f puntos\n", B, B * 100 / F
    printf "  - codigo (motor, USB, nucleo)      %6d B  -> %.1f puntos\n", f - I - B, (f - I - B) * 100 / F
  } else {
    printf "  (los blobs de chess no estan en este binario: no es el .elf de la Due?)\n"
  }
  printf "sram   %7d B de %d  (%.1f %%)\n", r, S, r * 100 / S
  if (f > F) printf "AVISO: no cabe en flash\n"
  if (r > S) printf "AVISO: no cabe en SRAM\n"
}'
