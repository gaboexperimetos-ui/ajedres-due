@echo off
setlocal enableextensions
rem Lanzador del tablero desde la unidad AJEDREZ de la Arduino Due.
rem Levanta el servidor local (SERVIDOR.PS1) oculto y abre el tablero.
set "PS1=%~dp0SERVIDOR.PS1"
set "PWR=%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe"
if not exist "%PWR%" set "PWR=powershell.exe"
if not exist "%PS1%" (
  echo No se encuentra SERVIDOR.PS1 junto a este archivo.
  echo Abre la unidad AJEDREZ y vuelve a intentarlo.
  pause
  exit /b 1
)
rem -WindowStyle Hidden: PowerShell se oculta a si misma, asi que no queda la
rem ventana minimizada que habia que no cerrar (y que alguien cerraba).
start "Ajedrez Due" /min "%PWR%" -NoProfile -NonInteractive -ExecutionPolicy Bypass -WindowStyle Hidden -File "%PS1%"
echo Tablero lanzado en segundo plano. Se apaga solo tras 60 min sin uso,
echo o ejecuta PARAR.CMD de esta unidad para cerrarlo ya.
timeout /t 3 /nobreak >nul
exit /b 0
