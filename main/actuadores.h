#ifndef ACTUADORES_H
#define ACTUADORES_H

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

/*
 * Capa de drivers de las salidas: LEDs, ventilador (GPIO) y servo (PWM con LEDC).
 * Regla de diseno: SOLO la tarea de control llama a estas funciones.
 * Con un unico dueno no hay dos tareas escribiendo el mismo pin, asi que no hace falta mutex.
 */

esp_err_t actuadores_init(void);

void led_verde(bool encendido);
void led_rojo(bool encendido);
void ventilador(bool encendido);

/* 0..180 grados -> pulso de 1000..2000 us cada 20 ms (50 Hz), segun el datasheet del SG90. */
esp_err_t servo_grados(uint32_t grados);

/* Estado seguro: ventilador apagado y compuerta cerrada. */
void actuadores_seguro(void);

#endif
