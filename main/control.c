#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "alarm.h"
#include "control.h"

#define PIN_LED_ALARM     GPIO_NUM_27  /* LED externo, con resistencia en serie */
#define PIN_LED_BOARD     GPIO_NUM_13  /* LED azul soldado en la Thing Plus     */

#define QUEUE_LEN         5      /* lecturas que pueden esperar en la cola    */
#define SENSOR_TIMEOUT_MS 3000   /* 3 s sin lecturas = algo anda mal          */
#define CALIB_SAMPLES     5      /* lecturas para estimar el ambiente         */
#define OFFSET_CENTI      200    /* umbral = ambiente + 2,00 C                */
#define HYST_CENTI        50     /* histeresis de 0,50 C                      */
#define LAMP_TEST_MS      1000   /* al encender, LED prendido 1 s             */

static const char *const TAG = "CONTROL";
static QueueHandle_t s_temps;    /* cola: tarea del sensor -> tarea de control */

void control_post_temperature(int32_t centi)
{
    if (s_temps == NULL) return;
    /* Timeout 0: si la cola esta llena, se descarta la lectura y el sensor sigue. */
    if (xQueueSend(s_temps, &centi, 0) != pdTRUE) {
        ESP_LOGW(TAG, "cola llena: lectura descartada");
    }
}

/* Unico lugar del programa que enciende o apaga los LEDs. */
static void leds_set(uint32_t on)
{
    (void)gpio_set_level(PIN_LED_ALARM, on);
    (void)gpio_set_level(PIN_LED_BOARD, on);
}

static void control_task(void *arg)
{
    (void)arg;
    alarm_state_t state = ALARM_NORMAL;
    alarm_limits_t lim = { .on_centi = 0, .off_centi = 0 };
    int32_t calib_sum = 0;
    int calib_count = 0;

    /* Prueba de lampara: confirma el cableado del LED antes de usarlo. */
    leds_set(1);
    vTaskDelay(pdMS_TO_TICKS(LAMP_TEST_MS));
    leds_set(0);

    for (;;) {
        int32_t centi = 0;
        /* La tarea duerme aqui, sin usar CPU, hasta que llega una lectura. */
        if (xQueueReceive(s_temps, &centi, pdMS_TO_TICKS(SENSOR_TIMEOUT_MS)) != pdTRUE) {
            ESP_LOGW(TAG, "sin lecturas del sensor en %d ms", SENSOR_TIMEOUT_MS);
            continue;
        }

        /* Primeras lecturas: promedio del ambiente. No tocar el sensor al encender. */
        if (calib_count < CALIB_SAMPLES) {
            calib_sum += centi;
            calib_count++;
            ESP_LOGI(TAG, "calibrando ambiente %d/%d", calib_count, CALIB_SAMPLES);
            if (calib_count == CALIB_SAMPLES) {
                const int32_t ambient = calib_sum / CALIB_SAMPLES;
                lim.on_centi = ambient + OFFSET_CENTI;
                lim.off_centi = lim.on_centi - HYST_CENTI;
                ESP_LOGI(TAG, "ambiente=%.2f C -> enciende en %.2f C, apaga en %.2f C",
                         ambient / 100.0, lim.on_centi / 100.0, lim.off_centi / 100.0);
            }
            continue;
        }

        const alarm_state_t next = alarm_step(state, centi, &lim);
        if (next != state) {
            ESP_LOGW(TAG, "%s -> %s", alarm_name(state), alarm_name(next));
            state = next;
            leds_set(state == ALARM_ACTIVE ? 1U : 0U);
        }
        ESP_LOGI(TAG, "T=%.2f C | enciende en %.2f | %s",
                 centi / 100.0, lim.on_centi / 100.0, alarm_name(state));
    }
}

esp_err_t control_start(void)
{
    s_temps = xQueueCreate(QUEUE_LEN, sizeof(int32_t));
    if (s_temps == NULL) return ESP_ERR_NO_MEM;

    const gpio_config_t leds = {
        .pin_bit_mask = (1ULL << PIN_LED_ALARM) | (1ULL << PIN_LED_BOARD),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    const esp_err_t err = gpio_config(&leds);
    if (err != ESP_OK) return err;

    /* Prioridad 6, mayor que la del sensor (5): casi siempre esta dormida
       esperando la cola, y cuando llega un dato responde de inmediato. */
    if (xTaskCreate(control_task, "control", 4096, NULL, 6, NULL) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}