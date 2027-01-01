#include <string.h>
#include "oled.h"

#define OLED_TIMEOUT_MS 100
#define CTRL_COMANDO    0x00U   /* primer byte: lo que sigue son comandos */
#define CTRL_DATOS      0x40U   /* primer byte: lo que sigue son pixeles  */

/* Secuencia de arranque estandar del SSD1306 para 128x64 con fuente interna (charge pump). */
static const uint8_t INIT[] = {
    CTRL_COMANDO,
    0xAE,         /* pantalla apagada mientras se configura     */
    0xD5, 0x80,   /* reloj interno                              */
    0xA8, 0x3F,   /* 64 filas                                   */
    0xD3, 0x00,   /* sin desplazamiento vertical                */
    0x40,         /* empieza en la fila 0                       */
    0x8D, 0x14,   /* charge pump encendido (modulo sin 7-12 V)  */
    0x20, 0x00,   /* direccionamiento horizontal: 1024 bytes seguidos */
    0xA1,         /* columnas en orden normal para este modulo  */
    0xC8,         /* filas de arriba hacia abajo                */
    0xDA, 0x12,   /* conexion de filas para 128x64              */
    0x81, 0xCF,   /* contraste                                  */
    0xD9, 0xF1,   /* precarga                                   */
    0xDB, 0x40,   /* nivel VCOMH                                */
    0xA4,         /* muestra la RAM                             */
    0xA6,         /* normal (no invertida)                      */
    0x2E,         /* sin desplazamiento automatico              */
    0xAF,         /* pantalla encendida                         */
};

esp_err_t oled_init(oled_t *o, i2c_master_bus_handle_t bus)
{
    if (o == NULL || bus == NULL) return ESP_ERR_INVALID_ARG;
    o->lista = false;
    if (o->dev == NULL) {
        const i2c_device_config_t cfg = {
            .dev_addr_length = I2C_ADDR_BIT_LEN_7,
            .device_address = OLED_ADDR,
            .scl_speed_hz = 400000,   /* 1 KB por imagen: a 400 kHz tarda ~25 ms */
        };
        const esp_err_t err = i2c_master_bus_add_device(bus, &cfg, &o->dev);
        if (err != ESP_OK) return err;
    }
    const esp_err_t err = i2c_master_transmit(o->dev, INIT, sizeof INIT, OLED_TIMEOUT_MS);
    if (err == ESP_OK) o->lista = true;
    return err;
}

esp_err_t oled_mostrar(oled_t *o, const oled_fb_t *fb)
{
    if (o == NULL || fb == NULL || !o->lista) return ESP_ERR_INVALID_STATE;
    /* Ventana completa: columnas 0..127 y paginas 0..7. */
    static const uint8_t ventana[] = { CTRL_COMANDO, 0x21, 0, 127, 0x22, 0, 7 };
    esp_err_t err = i2c_master_transmit(o->dev, ventana, sizeof ventana, OLED_TIMEOUT_MS);
    if (err != ESP_OK) { o->lista = false; return err; }
    /* Byte de control + 1024 bytes de pixeles en una sola transaccion. static: no gasta pila. */
    static uint8_t trama[1 + OLED_BYTES];
    trama[0] = CTRL_DATOS;
    memcpy(&trama[1], fb->buf, OLED_BYTES);
    err = i2c_master_transmit(o->dev, trama, sizeof trama, OLED_TIMEOUT_MS);
    if (err != ESP_OK) o->lista = false;
    return err;
}
