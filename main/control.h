#ifndef CONTROL_H
#define CONTROL_H

#include <stdint.h>
#include "esp_err.h"
#include "fsm.h"

/* Crea la cola de eventos, configura actuadores y boton, y lanza la tarea de control. */
esp_err_t control_start(void);

/* Productores de la cola. No bloquean: si la cola esta llena, la lectura se descarta. */
void control_post_temperature(int32_t centi);   /* BMP280: temperatura ambiente      */
void control_post_tubo(int32_t centi);          /* MAX6675: temperatura dentro del tubo */

/*
 * Copia del estado para el servidor web (protegida con seccion critica).
 * Hito 3: el control usa la DIFERENCIA tubo - ambiente, corregida con el offset que se
 * mide en INICIO (los dos sensores en el mismo aire). sp_on y sp_off son umbrales de esa
 * diferencia, no temperaturas absolutas.
 */
typedef struct {
    fsm_estado_t estado;
    int32_t sp_on;          /* 0 mientras calibra                               */
    int32_t sp_off;
    int32_t offset_centi;   /* tubo - ambiente medido en INICIO (error entre sensores) */
    int32_t delta_centi;    /* ultima diferencia corregida que vio la FSM        */
} control_info_t;

control_info_t control_info(void);

#endif
