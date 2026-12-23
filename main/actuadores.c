#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_log.h"
#include "board_pins.h"
#include "actuadores.h"

/* PWM del servo: el SG90 espera un pulso cada 20 ms (50 Hz).
   Con 14 bits de resolucion, el periodo de 20 ms se divide en 16384 pasos (~1,2 us cada uno). */
#define SERVO_FREQ_HZ      50
#define SERVO_RES          LEDC_TIMER_14_BIT
#define SERVO_PASOS        (1U << 14)
#define SERVO_PERIODO_US   20000U
#define SERVO_MIN_US       1000U    /* 0 grados   */
#define SERVO_MAX_US       2000U    /* 180 grados */

#define SERVO_MODO         LEDC_LOW_SPEED_MODE
#define SERVO_TIMER        LEDC_TIMER_0
#define SERVO_CANAL        LEDC_CHANNEL_0

static const char *const TAG = "ACTUADORES";

esp_err_t actuadores_init(void)
{
    /* El nivel de "apagado" se deja escrito ANTES de configurar el pin como salida.
       El rele se activa con nivel bajo y el pin parte en 0: sin esto, recibiria una
       orden de encendido por un instante en cada arranque. */
    ventilador(false);

    /* LEDs y ventilador: salidas digitales simples. */
    const gpio_config_t salidas = {
        .pin_bit_mask = (1ULL << PIN_LED_VERDE) | (1ULL << PIN_LED_ROJO) | (1ULL << PIN_VENTILADOR),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    esp_err_t err = gpio_config(&salidas);
    if (err != ESP_OK) return err;

    /* Servo: un timer de LEDC genera la frecuencia y un canal saca el pulso por el pin. */
    const ledc_timer_config_t timer = {
        .speed_mode = SERVO_MODO,
        .duty_resolution = SERVO_RES,
        .timer_num = SERVO_TIMER,
        .freq_hz = SERVO_FREQ_HZ,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    err = ledc_timer_config(&timer);
    if (err != ESP_OK) return err;

    const ledc_channel_config_t canal = {
        .gpio_num = PIN_SERVO,
        .speed_mode = SERVO_MODO,
        .channel = SERVO_CANAL,
        .timer_sel = SERVO_TIMER,
        .duty = 0,
        .hpoint = 0,
    };
    err = ledc_channel_config(&canal);
    if (err != ESP_OK) return err;

    return servo_grados(0);   /* compuerta cerrada */
}

void led_verde(bool encendido)  { (void)gpio_set_level(PIN_LED_VERDE, encendido ? 1U : 0U); }
void led_rojo(bool encendido)   { (void)gpio_set_level(PIN_LED_ROJO, encendido ? 1U : 0U); }
void ventilador(bool encendido)
{
    /* La polaridad depende del hardware (rele o transistor): ver board_pins.h. */
    (void)gpio_set_level(PIN_VENTILADOR, encendido ? VENTILADOR_NIVEL_ON : !VENTILADOR_NIVEL_ON);
}

esp_err_t servo_grados(uint32_t grados)
{
    if (grados > 180U) grados = 180U;
    /* Regla de tres: grados -> microsegundos de pulso -> pasos del PWM. */
    const uint32_t pulso_us = SERVO_MIN_US + (grados * (SERVO_MAX_US - SERVO_MIN_US)) / 180U;
    const uint32_t duty = (pulso_us * SERVO_PASOS) / SERVO_PERIODO_US;
    esp_err_t err = ledc_set_duty(SERVO_MODO, SERVO_CANAL, duty);
    if (err == ESP_OK) err = ledc_update_duty(SERVO_MODO, SERVO_CANAL);
    if (err != ESP_OK) ESP_LOGE(TAG, "servo: %s", esp_err_to_name(err));
    return err;
}

void actuadores_seguro(void)
{
    ventilador(false);
    (void)servo_grados(0);
}
