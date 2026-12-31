#ifndef OLED_H
#define OLED_H

#include <stdbool.h>
#include "esp_err.h"
#include "driver/i2c_master.h"
#include "oled_gfx.h"

/* Pantalla OLED 0,96" 128x64 con controlador SSD1306 por I2C (GME12864-11, direccion 0x3C). */
#define OLED_ADDR 0x3CU

typedef struct {
    i2c_master_dev_handle_t dev;
    bool lista;
} oled_t;

/* Agrega la pantalla al bus I2C que ya existe (el mismo del BMP280) y la configura.
   Si la pantalla no responde devuelve error y el resto del sistema sigue igual. */
esp_err_t oled_init(oled_t *o, i2c_master_bus_handle_t bus);

/* Envia la imagen completa (1024 bytes) a la pantalla. */
esp_err_t oled_mostrar(oled_t *o, const oled_fb_t *fb);

#endif
