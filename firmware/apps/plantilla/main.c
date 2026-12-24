/*
 * Plantilla de firmware portable.
 *
 * Compila para el PC con:  make -C firmware/apps/plantilla test
 * En una placa real, sustituye main() por el punto de entrada del chip
 * y llama a step() desde el loop o el timer principal.
 */

#include <stdio.h>
#include <stdbool.h>
#include <stdint.h>

#define BLINK_PERIOD_MS 500
#define TICKS_PER_MS    1u   /* Ajustar al reloj real del microcontrolador */

static uint32_t ticks = 0;

/* --- Lo que hay que implementar por placa --- */
static void board_init(void)
{
    /* Configurar el pin del LED como salida. */
}

static void board_write_led(bool on)
{
    printf("  LED: %s\n", on ? "ON" : "OFF");
}

/* --- Logica portable, igual en todas las placas --- */
static void step(void)
{
    ticks += BLINK_PERIOD_MS * TICKS_PER_MS;
    board_write_led((ticks / (BLINK_PERIOD_MS * TICKS_PER_MS)) % 2 == 0);
}

int main(void)
{
    board_init();
    printf("Plantilla de firmware iniciada\n");

    for (int i = 0; i < 4; i++) {
        step();
    }

    return 0;
}
