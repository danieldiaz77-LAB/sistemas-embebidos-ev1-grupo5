#ifndef CONTROL_H
#define CONTROL_H

#include <stdint.h>
#include "esp_err.h"

/* Crea la cola, configura el LED y lanza la tarea de control. */
esp_err_t control_start(void);

/* La llama la tarea del sensor con cada lectura valida. No bloquea. */
void control_post_temperature(int32_t centi);

#endif