#include "driver/gpio.h"
#include "board_pins.h"
#include "actuadores.h"

esp_err_t actuadores_init(void)
{
    /* El nivel de "apagado" se deja escrito ANTES de configurar el pin como salida.
       Asi el rele no recibe una orden de encendido por un instante en cada arranque. */
    ventilador(false);

    /* LEDs y ventilador: salidas digitales simples. */
    const gpio_config_t salidas = {
        .pin_bit_mask = (1ULL << PIN_LED_VERDE) | (1ULL << PIN_LED_ROJO) | (1ULL << PIN_VENTILADOR),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    return gpio_config(&salidas);
}

void led_verde(bool encendido)  { (void)gpio_set_level(PIN_LED_VERDE, encendido ? 1U : 0U); }
void led_rojo(bool encendido)   { (void)gpio_set_level(PIN_LED_ROJO, encendido ? 1U : 0U); }
void ventilador(bool encendido)
{
    /* La polaridad depende del modulo de rele: ver board_pins.h. */
    (void)gpio_set_level(PIN_VENTILADOR, encendido ? VENTILADOR_NIVEL_ON : !VENTILADOR_NIVEL_ON);
}

void actuadores_seguro(void)
{
    ventilador(false);
}
