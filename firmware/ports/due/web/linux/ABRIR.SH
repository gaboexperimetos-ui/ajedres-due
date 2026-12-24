#!/bin/sh
DIR=$(cd "$(dirname "$0")" && pwd)
if ! command -v python3 >/dev/null 2>&1; then
  echo "Falta python3 para abrir el tablero."
  sleep 10
  exit 1
fi
nohup python3 "$DIR/SERVIDOR.PY" </dev/null >/tmp/ajedrez-due.log 2>&1 &
