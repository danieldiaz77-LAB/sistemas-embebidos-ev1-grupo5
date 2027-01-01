#ifndef MAX6675_DECODE_H
#define MAX6675_DECODE_H

#include <stdint.h>

/*
 * Decodifica la palabra de 16 bits del MAX6675 (datasheet de Analog Devices):
 *   D15     bit falso de signo, siempre 0
 *   D14..D3 temperatura, 12 bits, 0,25 C por paso (0 a 1023,75 C)
 *   D2      1 = termocupla abierta (cable suelto o cortado)
 *   D1      identificador del chip, siempre 0
 *   D0      triestado
 * C puro, sin ESP-IDF: se prueba en el PC (tests/max6675_host.c).
 */
typedef enum {
    MAX6675_OK = 0,
    MAX6675_ABIERTA,    /* D2 = 1: termocupla desconectada             */
    MAX6675_INVALIDA,   /* bits fijos con valor imposible: sin modulo  */
} max6675_resultado_t;

static inline max6675_resultado_t max6675_decodificar(uint16_t raw, int32_t *centi)
{
    /* 0xFFFF: SO flotando con pull-up (modulo ausente). 0x0000: SO pegado a GND.
       Se rechaza 0x0000 aunque sea 0,00 C, porque en esta maqueta nunca se mide 0 C. */
    if (raw == 0xFFFFu || raw == 0x0000u) return MAX6675_INVALIDA;
    if ((raw & 0x8000u) != 0u || (raw & 0x0002u) != 0u) return MAX6675_INVALIDA;
    if ((raw & 0x0004u) != 0u) return MAX6675_ABIERTA;
    if (centi != NULL) *centi = (int32_t)((raw >> 3) & 0x0FFFu) * 25;   /* pasos de 0,25 C */
    return MAX6675_OK;
}

#endif
