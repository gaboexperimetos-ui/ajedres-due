#!/usr/bin/env bash
# Vigila la Due por el USB nativo (2341:003e) y abre el tablero al conectarla.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
LAUNCH="$ROOT/firmware/ports/due/web/desktop.sh"
DEVICES="${USB_DEVICES:-/sys/bus/usb/devices}"

has_due() {
  local d
  for d in "$DEVICES"/*; do
    [ -r "$d/idVendor" ] && [ -r "$d/idProduct" ] || continue
    if [ "$(cat "$d/idVendor")" = "2341" ]; then
      case "$(cat "$d/idProduct")" in
        003e) return 0 ;;
      esac
    fi
  done
  return 1
}

# En Linux el tablero lo abre este servicio; apaga el tecleado HID del firmware
# (Win+R + cmd) antes de que dispare para no escribir en el escritorio.
disable_kbd() {
  python3 - <<'PY' 2>/dev/null || true
import glob, os, termios, time
ports = []
for _ in range(30):
    ports = sorted(glob.glob('/dev/ttyACM*'))
    if ports:
        break
    time.sleep(0.05)
for name in ports:
    try:
        fd = os.open(name, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    except Exception:
        continue
    try:
        a = termios.tcgetattr(fd)
        a[0] = 0
        a[1] = 0
        a[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
        a[3] = 0
        a[4] = termios.B115200
        a[5] = termios.B115200
        a[6][termios.VMIN] = 0
        a[6][termios.VTIME] = 0
        termios.tcsetattr(fd, termios.TCSANOW, a)
        time.sleep(0.15)
        os.write(fd, b'kbd off\n')
        time.sleep(0.05)
    except Exception:
        pass
    finally:
        try:
            os.close(fd)
        except Exception:
            pass
PY
}

# El servicio arranca antes que el escritorio: toma DISPLAY/Wayland del gestor
# de sesion para que Chromium pueda abrir la ventana.
import_display() {
  local line
  while IFS= read -r line; do
    case "$line" in
      DISPLAY=*|WAYLAND_DISPLAY=*|XAUTHORITY=*|XDG_SESSION_TYPE=*) export "$line" ;;
    esac
  done < <(systemctl --user show-environment 2>/dev/null || true)
}

present=0
launch_pid=""
launch_at=0
next_try=0
echo "Vigilando la Due (2341:003e, USB nativo)."
while true; do
  if has_due; then
    now=$(date +%s)
    if [ "$present" = 0 ]; then
      if [ "$now" -ge "$next_try" ]; then
        disable_kbd
        import_display
        if [ -z "${WAYLAND_DISPLAY:-}${DISPLAY:-}" ]; then
          # Sesion grafica aun no lista (arranque): reintentar en unos segundos.
          next_try=$((now + 3))
        else
          echo "$(date '+%H:%M:%S') Due conectada: abriendo el tablero."
          "$LAUNCH" >/dev/null 2>&1 &
          launch_pid=$!
          launch_at=$now
          present=1
        fi
      fi
    elif [ -n "$launch_pid" ] && ! kill -0 "$launch_pid" 2>/dev/null; then
      # Si la ventana se cerro enseguida o Chromium fallo, reintentar.
      if wait "$launch_pid"; then rc=0; else rc=$?; fi
      launch_pid=""
      if [ "$rc" -ne 0 ] || [ $((now - launch_at)) -lt 12 ]; then
        echo "$(date '+%H:%M:%S') El tablero se cerro al arrancar: reintentando."
        present=0
        next_try=$((now + 5))
      fi
    fi
  else
    present=0
    launch_pid=""
  fi
  sleep 0.5
done
