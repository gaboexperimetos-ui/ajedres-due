# Puertos (ports)

Un subdirectorio por microcontrolador. Cada uno aísla lo específico del chip
para que el código de `core/` y `common/` no cambie nunca.

Esperado en cada puerto:

```
esp32/    o   stm32/    o   rp2040/    o   avr/
├── board_init()        Configura relojes, GPIO y periféricos mínimos
├── board_write_led()   LED de actividad
├── linker script        o referencia al del SDK
├── startup              vector de interrupciones, o el del SDK
├── sdkconfig / CMakeLists.txt / Makefile
└── README.md            pinout, clock, cómo flashear
```

Regla: si un cambio obliga a tocar `core/`, probablemente pertenece al puerto.
