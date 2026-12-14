#ifndef CONTROL_H
#define CONTROL_H

#include <stdint.h>
#include "esp_err.h"
#include "fsm.h"

/* Crea la cola de eventos, configura actuadores y boton, y lanza la tarea de control. */
esp_err_t control_start(void);

/* La llama la tarea del sensor con cada lectura valida. No bloquea. */
void control_post_temperature(int32_t centi);

/* Copia del estado para el servidor web (protegida con seccion critica). */
typedef struct {
    fsm_estado_t estado;
    int32_t sp_on;        /* 0 mientras calibra */
    int32_t sp_off;
} control_info_t;

control_info_t control_info(void);

#endif
