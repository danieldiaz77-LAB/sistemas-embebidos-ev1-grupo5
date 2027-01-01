#ifndef PANTALLA_H
#define PANTALLA_H

#include <stdbool.h>
#include <stdint.h>
#include "fsm.h"
#include "oled_gfx.h"

/*
 * Que muestra la pantalla OLED. C puro (se prueba en el PC con tests/oled_host.c).
 * La tarea "temperature" junta estos datos una vez por segundo y llama a pantalla_dibujar.
 */
typedef struct {
    fsm_estado_t estado;
    bool calibrando;        /* INICIO sin umbral todavia (midiendo el offset)   */
    bool amb_ok;            /* hay lectura reciente del BMP280                  */
    int32_t amb_centi;
    bool tubo_ok;           /* hay lectura reciente del MAX6675                 */
    bool tubo_abierta;      /* el MAX6675 avisa termocupla desconectada         */
    int32_t tubo_centi;
    int32_t delta_centi;    /* tubo - ambiente - offset, la que usa la FSM      */
    int32_t sp_on_centi;    /* umbral de enfriamiento (0 mientras calibra)      */
    bool ventilador;
} pantalla_datos_t;

/* Formatea centesimas como "27.5" (o "+5.2" con signo). Devuelve buf. */
const char *pantalla_temp(char *buf, unsigned n, int32_t centi, bool con_signo);

void pantalla_dibujar(oled_fb_t *fb, const pantalla_datos_t *d);

#endif
