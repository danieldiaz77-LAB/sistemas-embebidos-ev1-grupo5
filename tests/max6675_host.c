/* Prueba SIL del decodificador del MAX6675: gcc -Imain tests/max6675_host.c && ./a.out */
#include <stdio.h>
#include "max6675_decode.h"

static int fallas = 0, total = 0;
static void caso(int ok, const char *nombre)
{
    total++;
    if (!ok) { fallas++; printf("FALLA: %s\n", nombre); }
}

int main(void)
{
    int32_t c = -1;
    caso(max6675_decodificar((uint16_t)(100u << 3), &c) == MAX6675_OK && c == 2500, "100 pasos = 25,00 C");
    caso(max6675_decodificar((uint16_t)(101u << 3), &c) == MAX6675_OK && c == 2525, "un paso = 0,25 C");
    caso(max6675_decodificar((uint16_t)(4095u << 3), &c) == MAX6675_OK && c == 102375, "maximo 1023,75 C");
    caso(max6675_decodificar((uint16_t)((100u << 3) | 0x4u), &c) == MAX6675_ABIERTA, "D2 = termocupla abierta");
    caso(max6675_decodificar(0xFFFFu, &c) == MAX6675_INVALIDA, "0xFFFF = modulo ausente");
    caso(max6675_decodificar(0x0000u, &c) == MAX6675_INVALIDA, "0x0000 = SO pegado a GND");
    caso(max6675_decodificar((uint16_t)((100u << 3) | 0x8000u), &c) == MAX6675_INVALIDA, "D15 en 1 es imposible");
    caso(max6675_decodificar((uint16_t)((100u << 3) | 0x2u), &c) == MAX6675_INVALIDA, "D1 en 1 es imposible");
    c = 777;
    caso(max6675_decodificar((uint16_t)((100u << 3) | 0x4u), &c) == MAX6675_ABIERTA && c == 777, "con error no toca la salida");
    caso(max6675_decodificar((uint16_t)((100u << 3) | 0x1u), &c) == MAX6675_OK && c == 2500, "D0 se ignora");
    printf("%d/%d pruebas OK\n", total - fallas, total);
    return fallas != 0;
}
