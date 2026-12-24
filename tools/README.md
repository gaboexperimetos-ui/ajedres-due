# Tools

Toolchains instaladas localmente. Todo aquí queda fuera de git (ver `.gitignore`).

Nada instalado todavía. Candidatos:

- `arm-none-eabi/` — STM32, RP2040, y casi todo ARM Cortex-M
- `esp/` — ESP-IDF
- `picotool`, `openocd`, `st-flash` — flashear y depurar

Instalación sugerida en CachyOS:

```bash
sudo pacman -S arm-none-eabi-gcc arm-none-eabi-newlib openocd
```

Documenta aquí la versión exacta instalada de cada herramienta, para poder
reproducir el entorno.
