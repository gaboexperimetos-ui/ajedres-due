#!/usr/bin/env bash
# Detecta microcontroladores conectados por USB y sugiere la toolchain.
set -uo pipefail

# VID:PID conocidos -> nombre y toolchain
declare -A KNOWN=(
  [303a:0002]="ESP32-C3 (Espressif) -> esp-idf / arduino-cli"
  [303a:1001]="ESP32-S2/S3 (Espressif) -> esp-idf / arduino-cli"
  [10c4:ea60]="ESP32-CP2102 (Espressif) -> esp-idf / arduino-cli"
  [1a86:7523]="CH340 (USB-serial) -> arduino-cli"
  [1a86:55d4]="CH9102 (USB-serial) -> arduino-cli"
  [0403:6001]="FT232 (USB-serial) -> arduino-cli"
  [2341:003d]="Arduino Due (Prog. Port) -> arduino-cli SAM (SAM3X8E)"
  [2341:003e]="Arduino Due (Native USB) -> arduino-cli SAM (SAM3X8E)"
  [2341:0043]="Arduino Uno (official) -> arduino-cli AVR"
  [2341:0243]="Arduino Uno R4 (official) -> arduino-cli"
  [2a03:0043]="Arduino Uno (org) -> arduino-cli AVR"
  [1b4f:9206]="RP2040 (Pico) -> pico-sdk / picotool"
  [2e8a:0003]="RP2040 (Pico, vendor) -> pico-sdk / picotool"
  [0483:3748]="STM32 ST-Link (debug) -> openocd / st-flash"
  [0483:374b]="ST-Link V3 -> openocd / st-flash"
  [1366:0105]="SEGGER J-Link -> openocd"
  [0663:0101]="PX4 / STM32 bootloader -> esptool/st-flash"
  # Perifericos que NO son microcontroladores
  [322e:202c]="(webcam, no es MCU)"
  [1ea7:0064]="(mouse, no es MCU)"
  [13d3:3563]="(adaptador inalambrico, no es MCU)"
  [0b05:6208]="(audio USB, no es MCU)"
)

found=0

echo "=== Puertos serie ==="
if compgen -G "/dev/ttyACM*" > /dev/null || compgen -G "/dev/ttyUSB*" > /dev/null; then
  for d in /dev/ttyACM* /dev/ttyUSB*; do
    [ -e "$d" ] || continue
    printf '  %-16s %s\n' "$d" "$(stat -c '%A %U:%G' "$d")"
    for link in /dev/serial/by-id/*; do
      [ -e "$link" ] || continue
      printf '    %s\n' "$(basename "$link" | sed 's/^usb-//; s/-if[0-9]*$//')"
    done
    if [ -r "$d" ] && [ -w "$d" ]; then
      echo "    permisos: OK"
    else
      echo "    permisos: SIN ACCESO. Anade tu usuario al grupo propietario:"
      grp=$(stat -c '%G' "$d")
      echo "      sudo usermod -aG $grp \$USER   (luego cierra la sesion y vuelve a entrar)"
      echo "      temporalmente: sudo chmod a+rw $d"
    fi
    found=1
  done
else
  echo "  (ninguno)"
fi

echo
echo "=== Dispositivos USB ==="
if command -v lsusb > /dev/null; then
  out=$(lsusb 2>/dev/null | tail -n +2)
  if [ -z "$out" ]; then
    echo "  (ninguno)"
  else
    # Formato: "Bus 001 Device 002: ID 1d6b:0002 Fabricante Producto"
    while IFS= read -r line; do
      id=$(sed -n 's/.*ID \([0-9a-f]\{4\}:[0-9a-f]\{4\}\).*/\1/p' <<< "$line")
      [ -n "$id" ] || continue
      # Descarta hubs raíz, no son dispositivos del usuario.
      [[ "$id" == 1d6b:* ]] && continue
      key=${id,,}
      name=${KNOWN[$key]:-}
      if [ -z "$name" ]; then
        name="(no reconocido)"
      elif [[ "$name" != *"no es MCU"* ]]; then
        found=1
      fi
      printf '  %-12s %s\n' "$id" "$name"
    [[ "$key" == "2341:003d" ]] && echo "               ^ Programming: programa y pasa Serial (UART0)."
    done <<< "$out"
  fi
else
  echo "  lsusb no instalado: sudo pacman -S usbutils"
fi

echo
if [ "$found" -eq 0 ]; then
  echo "No se detecto ningun microcontrolador."
  echo "Revisa el cable: debe ser de datos, no solo de carga."
  echo "Si es una placa China sin chip USB-serial, instala el driver CH340/CH9102."
else
  echo "Microcontrolador detectado. Toolchain sugerida arriba."
  echo
  if command -v arduino-cli > /dev/null; then
    arduino-cli version | head -1
    arduino-cli core list 2>/dev/null | tail -n +2 | grep -v '^[[:space:]]*$' | sed 's/^/  core: /'
  else
    echo "Falta arduino-cli. Instalalo con:"
    echo "  curl -fsSL https://raw.githubusercontent.com/arduino/arduino-cli/master/install.sh | BINDIR=\$HOME/.local/bin sh"
    echo "  arduino-cli core install arduino:sam"
  fi
fi
