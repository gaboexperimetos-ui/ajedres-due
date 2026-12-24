@echo off
setlocal enableextensions
rem Detiene el servidor que lanzo ABRIR.CMD en este PC.
set "PS1=%~dp0SERVIDOR.PS1"
set "PWR=%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe"
if not exist "%PWR%" set "PWR=powershell.exe"
if not exist "%PS1%" (
  echo No se encuentra SERVIDOR.PS1 junto a este archivo.
  pause
  exit /b 1
)
"%PWR%" -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "%PS1%" -Stop
echo Si queda alguna ventana del tablero abierta, cierrala a mano.
pause
exit /b 0
