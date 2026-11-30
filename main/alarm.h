#ifndef ALARM_H
#define ALARM_H

#include <stdint.h>

/*
 * Maquina de estados (FSM) de la alarma de temperatura.
 * Es C puro, sin ESP-IDF: decide el estado, pero no toca el hardware.
 * Temperaturas en centesimas de grado (2084 = 20,84 C), igual que el driver.
 */
typedef enum {
    ALARM_NORMAL = 0,   /* temperatura bajo el umbral: LED apagado */
    ALARM_ACTIVE,       /* temperatura alta: LED encendido         */
} alarm_state_t;

/* Histeresis: se enciende al llegar a on_centi y se apaga recien al bajar a off_centi. */
typedef struct {
    int32_t on_centi;
    int32_t off_centi;
} alarm_limits_t;

/* Recibe el estado actual y una lectura; devuelve el estado siguiente. */
alarm_state_t alarm_step(alarm_state_t now, int32_t temp_centi, const alarm_limits_t *lim);

/* Nombre del estado para imprimirlo en el monitor. */
const char *alarm_name(alarm_state_t s);

#endif