#include <stddef.h>
#include "max6675.h"
#include "max6675_decode.h"

#define MAX6675_HZ 1000000   /* 1 MHz: el datasheet permite hasta 4,3 MHz */

esp_err_t max6675_init(max6675_t *s, spi_host_device_t host,
                       gpio_num_t sck, gpio_num_t so, gpio_num_t cs)
{
    if (s == NULL) return ESP_ERR_INVALID_ARG;
    const spi_bus_config_t bus = {
        .mosi_io_num = -1,          /* el MAX6675 no recibe datos */
        .miso_io_num = so,
        .sclk_io_num = sck,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = 4,
    };
    esp_err_t err = spi_bus_initialize(host, &bus, SPI_DMA_DISABLED);
    if (err != ESP_OK) return err;

    const spi_device_interface_config_t dev = {
        .clock_speed_hz = MAX6675_HZ,
        .mode = 0,                  /* reloj en reposo bajo, se lee en el flanco de subida */
        .spics_io_num = cs,
        .queue_size = 1,
    };
    err = spi_bus_add_device(host, &dev, &s->dev);
    if (err != ESP_OK) return err;

    /* Con pull-up, un modulo desconectado se lee 0xFFFF y se detecta como invalido. */
    return gpio_pullup_en(so);
}

esp_err_t max6675_read_centi(max6675_t *s, int32_t *centi)
{
    if (s == NULL || s->dev == NULL || centi == NULL) return ESP_ERR_INVALID_ARG;
    spi_transaction_t t = {
        .flags = SPI_TRANS_USE_RXDATA,
        .length = 16,
        .rxlength = 16,
    };
    const esp_err_t err = spi_device_polling_transmit(s->dev, &t);
    if (err != ESP_OK) return err;

    const uint16_t raw = (uint16_t)(((uint16_t)t.rx_data[0] << 8) | t.rx_data[1]);
    switch (max6675_decodificar(raw, centi)) {
    case MAX6675_OK:      return ESP_OK;
    case MAX6675_ABIERTA: return ESP_ERR_NOT_FOUND;
    default:              return ESP_ERR_INVALID_RESPONSE;
    }
}
