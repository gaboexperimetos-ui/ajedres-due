#!/usr/bin/env bash
# Abre el tablero como ventana de escritorio (Chromium --app) y sirve la web
# en localhost para que Web Serial funcione. Cierra el servidor al cerrar la ventana.
set -euo pipefail

WEB_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PORT=""
EXISTING=0

for p in 8123 8124 8125 8126; do
  BODY="$(curl -fsS --max-time 1 "http://127.0.0.1:$p/" 2>/dev/null || true)"
  if printf '%s' "$BODY" | grep -q '<title>Ajedrez Due</title>'; then
    PORT="$p"
    EXISTING=1
    break
  fi
  if ! curl -fsS --max-time 1 "http://127.0.0.1:$p/" >/dev/null 2>&1; then
    PORT="$p"
    break
  fi
done

if [ -z "$PORT" ]; then
  echo "Sin puerto libre para el tablero (8123-8126)." >&2
  exit 1
fi

URL="http://127.0.0.1:$PORT/"
SERVER_PID=""
if [ "$EXISTING" = 0 ]; then
  python3 "$WEB_DIR/bridge_server.py" "$PORT" >/dev/null 2>&1 &
  SERVER_PID=$!
  trap 'if [ -n "$SERVER_PID" ]; then kill "$SERVER_PID" 2>/dev/null || true; fi' EXIT
  for _ in $(seq 1 60); do
    curl -fsS --max-time 1 "$URL" >/dev/null 2>&1 && break
    sleep 0.1
  done
fi

CHROME="${CHROME_BIN:-}"
if [ -z "$CHROME" ]; then
  for c in chromium chromium-browser google-chrome google-chrome-stable microsoft-edge; do
    if command -v "$c" >/dev/null 2>&1; then
      CHROME="$(command -v "$c")"
      break
    fi
  done
fi
if [ -z "$CHROME" ]; then
  echo "No se encontro Chromium, Chrome ni Edge." >&2
  exit 1
fi

PROFILE="${XDG_DATA_HOME:-$HOME/.local/share}/ajedrez-due/chromium"
mkdir -p "$PROFILE"

"$CHROME" \
  --app="$URL" \
  --class=AjedrezDue \
  --user-data-dir="$PROFILE" \
  --no-first-run \
  --no-default-browser-check \
  --disable-features=Translate \
  --window-size=1120,840 \
  "$@" &
CHROME_PID=$!
wait "$CHROME_PID"
