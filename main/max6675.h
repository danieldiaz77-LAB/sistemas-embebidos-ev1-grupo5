#ifndef MAX6675_H
#define MAX6675_H

#include <stdint.h>
#include "esp_err.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"

/*
 * Driver del MAX6675 (convertidor de termocupla tipo K a digital).
 * SPI de solo lectura: CS, SCK y SO. Una lectura son 16 bits.
 * El chip tarda 0,22 s en convertir: leer como maximo cada 250 ms.
 */
typedef struct {
    spi_device_handle_t dev;
} max6675_t;

/* Crea el bus SPI y el dispositivo. Solo la tarea de la termocupla lo usa (dueno unico). */
esp_err_t max6675_init(max6675_t *s, spi_host_device_t host,
                       gpio_num_t sck, gpio_num_t so, gpio_num_t cs);

/* Lee la temperatura en centesimas de C (2525 = 25,25 C).
   ESP_ERR_NOT_FOUND: termocupla abierta. ESP_ERR_INVALID_RESPONSE: modulo ausente. */
esp_err_t max6675_read_centi(max6675_t *s, int32_t *centi);

#endif
