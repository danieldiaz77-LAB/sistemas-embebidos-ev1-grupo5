#ifndef ACTUADORES_H
#define ACTUADORES_H

#include <stdbool.h>
#include "esp_err.h"

/*
 * Capa de drivers de las salidas: LEDs y ventilador (GPIO digitales).
 * Hito 3: el servo de la compuerta se retiro; el ventilador es el unico actuador.
 * Regla de diseno: SOLO la tarea de control llama a estas funciones.
 * Con un unico dueno no hay dos tareas escribiendo el mismo pin, asi que no hace falta mutex.
 */

esp_err_t actuadores_init(void);

void led_verde(bool encendido);
void led_rojo(bool encendido);
void ventilador(bool encendido);

/* Estado seguro: ventilador apagado. */
void actuadores_seguro(void);

#endif
