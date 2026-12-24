@echo off
setlocal enableextensions
rem Lanzador del tablero desde la unidad AJEDREZ de la Arduino Due.
rem Levanta el servidor local (SERVIDOR.PS1) minimizado y abre el tablero.
set "PS1=%~dp0SERVIDOR.PS1"
set "PWR=%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe"
if not exist "%PWR%" set "PWR=powershell.exe"
if not exist "%PS1%" (
  echo No se encuentra SERVIDOR.PS1 junto a este archivo.
  echo Abre la unidad AJEDREZ y vuelve a intentarlo.
  pause
  exit /b 1
)
start "Ajedrez Due" /min "%PWR%" -NoProfile -ExecutionPolicy Bypass -File "%PS1%"
exit /b 0
