#!/usr/bin/env bash
# Instala el lanzador de la app de ajedrez, su acceso directo y la auto-apertura al conectar la Due.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
LAUNCH="$ROOT/firmware/ports/due/web/desktop.sh"
WATCH="$ROOT/scripts/usb-watch.sh"
ICON="$ROOT/firmware/ports/due/web/icon.svg"
chmod +x "$LAUNCH" "$WATCH"

APPS="${XDG_DATA_HOME:-$HOME/.local/share}/applications"
mkdir -p "$APPS"

DESKTOP_DIR=""
if command -v xdg-user-dir >/dev/null 2>&1; then
  DESKTOP_DIR="$(xdg-user-dir DESKTOP 2>/dev/null || true)"
fi
if [ -z "$DESKTOP_DIR" ] || [ "$DESKTOP_DIR" = "$HOME" ]; then
  for d in "$HOME/Escritorio" "$HOME/Desktop"; do
    if [ -d "$d" ]; then
      DESKTOP_DIR="$d"
      break
    fi
  done
fi

write_entry() {
  cat > "$1" <<EOF
[Desktop Entry]
Type=Application
Version=1.0
Name=Ajedrez Due
Comment=Tablero de ajedrez para la Arduino Due por USB
Exec=$LAUNCH
Icon=$ICON
Terminal=false
Categories=Game;BoardGame;
StartupNotify=true
StartupWMClass=AjedrezDue
EOF
  chmod +x "$1"
}

MENU_ENTRY="$APPS/ajedrez-due.desktop"
write_entry "$MENU_ENTRY"
echo "Lanzador instalado: $MENU_ENTRY"

if [ -n "$DESKTOP_DIR" ] && [ -d "$DESKTOP_DIR" ]; then
  SHORTCUT="$DESKTOP_DIR/Ajedrez Due.desktop"
  write_entry "$SHORTCUT"
  gio set "$SHORTCUT" metadata::trusted true 2>/dev/null || true
  echo "Acceso directo en el escritorio: $SHORTCUT"
else
  echo "No se encontro carpeta de escritorio; usa el menu de aplicaciones."
fi

# Auto-apertura al conectar la Due por el USB nativo.
if command -v systemctl >/dev/null 2>&1 && systemctl --user show-environment >/dev/null 2>&1; then
  UNIT_DIR="${XDG_CONFIG_HOME:-$HOME/.config}/systemd/user"
  mkdir -p "$UNIT_DIR"
  cat > "$UNIT_DIR/ajedrez-due-watch.service" <<EOF
[Unit]
Description=Abre Ajedrez Due al conectar la Arduino Due (USB nativo)
After=graphical-session.target

[Service]
Type=simple
ExecStart=$WATCH
Restart=always
RestartSec=2

[Install]
WantedBy=default.target
EOF
  systemctl --user daemon-reload
  systemctl --user enable ajedrez-due-watch.service >/dev/null
  systemctl --user restart ajedrez-due-watch.service
  echo "Auto-apertura instalada: $UNIT_DIR/ajedrez-due-watch.service"
else
  AUTOSTART="${XDG_CONFIG_HOME:-$HOME/.config}/autostart"
  mkdir -p "$AUTOSTART"
  cat > "$AUTOSTART/ajedrez-due-watch.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=Ajedrez Due (USB)
Exec=$WATCH
Terminal=false
X-GNOME-Autostart-enabled=true
EOF
  "$WATCH" >/dev/null 2>&1 &
  echo "Auto-apertura instalada: $AUTOSTART/ajedrez-due-watch.desktop"
fi

if ! grep -qs '2341.*003e' /etc/udev/rules.d/*.rules 2>/dev/null && [ ! -w /dev/ttyACM0 ]; then
  echo "Aviso: instala la regla udev para que Web Serial abra el puerto sin sudo:"
  echo "  sudo cp $ROOT/scripts/99-arduino-due.rules /etc/udev/rules.d/ && sudo udevadm control --reload && sudo udevadm trigger"
fi
echo "La auto-apertura tambien funciona si la Due ya estaba conectada al iniciar el servicio."
