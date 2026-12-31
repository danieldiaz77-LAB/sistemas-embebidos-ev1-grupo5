#include <stdio.h>
#include <stdbool.h>
#include <stdlib.h>
#include <inttypes.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_system.h"
#include "esp_random.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_http_server.h"
#include "nvs_flash.h"
#include "bmp280.h"
#include "max6675.h"
#include "oled.h"
#include "pantalla.h"
#include "control.h"
#include "board_pins.h"
#include "web_page.h"

#define SAMPLE_MS 1000U   /* periodo de muestreo: 1 s */
#define STALE_MS 3000     /* 3 periodos sin dato = lectura vieja */
#define AP_SSID "SBS-Grupo5"
#define AP_PASS "ColectorG5!"

/* Direccion del modulo confirmado; cambiarla solo despues de escanear el bus real. */
#define SENSOR_ADDR 0x76U

static const char * const TAG = "G5-WEB";
static SemaphoreHandle_t s_lock;
static uint32_t s_boot;
static struct {
    bool has_sample;
    int32_t centi;
    int64_t sampled_ms;
    uint32_t sequence;
    uint32_t errors;
    uint8_t chip;
    esp_err_t error;
    /* Termocupla (MAX6675): la escribe la tarea "termocupla" con el mismo mutex. */
    bool tubo_has;
    int32_t tubo_centi;
    int64_t tubo_ms;
    uint32_t tubo_errors;
    esp_err_t tubo_error;
} s_data = { .error = ESP_ERR_NOT_FINISHED, .tubo_error = ESP_ERR_NOT_FINISHED };

static int64_t now_ms(void) { return esp_timer_get_time() / 1000; }

static void publish(esp_err_t error, int32_t centi, uint8_t chip)
{
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) != pdTRUE) {
        ESP_LOGE(TAG, "snapshot mutex timeout; previous sample will expire");
        return;
    }
    s_data.error = error;
    s_data.chip = chip;
    if (error == ESP_OK) {
        s_data.centi = centi;
        s_data.sampled_ms = now_ms();
        s_data.has_sample = true;
        s_data.sequence++;
    } else { s_data.errors++; }
    if (xSemaphoreGive(s_lock) != pdTRUE) ESP_LOGE(TAG, "mutex release failed");
}

static void publish_tubo(esp_err_t error, int32_t centi)
{
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) != pdTRUE) {
        ESP_LOGE(TAG, "snapshot mutex timeout (tubo)");
        return;
    }
    s_data.tubo_error = error;
    if (error == ESP_OK) {
        s_data.tubo_centi = centi;
        s_data.tubo_ms = now_ms();
        s_data.tubo_has = true;
    } else { s_data.tubo_errors++; }
    if (xSemaphoreGive(s_lock) != pdTRUE) ESP_LOGE(TAG, "mutex release failed");
}

/* Unica duena del bus SPI: lee la termocupla cada 1 s. El MAX6675 tarda 0,22 s en convertir. */
static void termocupla_task(void *arg)
{
    (void)arg;
    max6675_t tc = {0};
    const esp_err_t init_error = max6675_init(&tc, SPI2_HOST, PIN_TC_SCK, PIN_TC_SO, PIN_TC_CS);
    if (init_error != ESP_OK) {
        publish_tubo(init_error, 0);
        ESP_LOGE(TAG, "termocupla init: %s", esp_err_to_name(init_error));
        vTaskDelete(NULL);
        return;
    }
    vTaskDelay(pdMS_TO_TICKS(500U));   /* deja terminar la primera conversion tras encender */
    TickType_t next = xTaskGetTickCount();
    for (;;) {
        int32_t centi = 0;
        const esp_err_t err = max6675_read_centi(&tc, &centi);
        publish_tubo(err, centi);
        if (err == ESP_OK) {
            control_post_tubo(centi);
            ESP_LOGI(TAG, "tubo=%"PRId32".%02"PRId32" C", centi / 100, centi % 100);
        } else if (err == ESP_ERR_NOT_FOUND) {
            ESP_LOGW(TAG, "termocupla abierta: revisar los cables + y - del modulo");
        } else {
            ESP_LOGW(TAG, "MAX6675: %s (revisar SO, CS, SCK y 3V3)", esp_err_to_name(err));
        }
        if (xTaskDelayUntil(&next, pdMS_TO_TICKS(SAMPLE_MS)) != pdTRUE) {
            vTaskDelay(pdMS_TO_TICKS(1U));
            next = xTaskGetTickCount();
        }
    }
}

/*
 * Pantalla OLED: la dibuja esta misma tarea, que es la unica duena del bus I2C.
 * Asi el BMP280 y la pantalla nunca compiten por el bus y no hace falta otro mutex.
 * Lee la termocupla con el mutex s_lock y el estado del control con control_info()
 * (seccion critica): las dos copias son rapidas y despues dibuja sin tener nada tomado.
 */
static void actualizar_pantalla(oled_t *oled, i2c_master_bus_handle_t bus, esp_err_t amb_err,
                                int32_t amb_centi, uint32_t *ciclos_sin_oled)
{
    static oled_fb_t fb;   /* 1 KB: fuera de la pila de la tarea */
    if (!oled->lista) {
        /* Reintenta cada 5 s: se puede enchufar la pantalla con el sistema andando. */
        if ((*ciclos_sin_oled)++ % 5U != 0U) return;
        const esp_err_t err = oled_init(oled, bus);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "OLED no responde en 0x%02X: %s", OLED_ADDR, esp_err_to_name(err));
            return;
        }
        ESP_LOGI(TAG, "OLED lista");
    }
    pantalla_datos_t d = { .amb_ok = amb_err == ESP_OK, .amb_centi = amb_centi };
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) == pdTRUE) {
        const int64_t edad = s_data.tubo_has ? now_ms() - s_data.tubo_ms : -1;
        d.tubo_ok = s_data.tubo_has && s_data.tubo_error == ESP_OK && edad >= 0 && edad <= STALE_MS;
        d.tubo_abierta = s_data.tubo_error == ESP_ERR_NOT_FOUND;
        d.tubo_centi = s_data.tubo_centi;
        if (xSemaphoreGive(s_lock) != pdTRUE) ESP_LOGE(TAG, "mutex release failed");
    }
    const control_info_t ctrl = control_info();
    const fsm_salidas_t sal = fsm_salidas(ctrl.estado);
    d.estado = ctrl.estado;
    d.calibrando = ctrl.estado == FSM_INICIO && ctrl.sp_on == 0;
    d.delta_centi = ctrl.delta_centi;
    d.sp_on_centi = ctrl.sp_on;
    d.ventilador = sal.ventilador;
    pantalla_dibujar(&fb, &d);
    const esp_err_t err = oled_mostrar(oled, &fb);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "OLED: %s (se reintenta)", esp_err_to_name(err));
        *ciclos_sin_oled = 1U;   /* espera 5 s antes de reintentar */
    }
}

/* Unica duena del I2C (BMP280 y OLED): el servidor HTTP nunca espera una transaccion del bus. */
static void sensor_task(void *arg)
{
    (void)arg;
    i2c_master_bus_handle_t bus = NULL;
    bmp280_t sensor = {0};
    bool ready = false;
    const i2c_master_bus_config_t cfg = {
        .i2c_port = I2C_NUM_0, .sda_io_num = PIN_I2C_SDA,
        .scl_io_num = PIN_I2C_SCL, .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7, .flags.enable_internal_pullup = false,
    };
    /* El bus se crea en la inicializacion, no dentro del ciclo de adquisicion. */
    const esp_err_t bus_error = i2c_new_master_bus(&cfg, &bus);
    if (bus_error != ESP_OK) {
        publish(bus_error, 0, 0);
        ESP_LOGE(TAG, "bus init: %s", esp_err_to_name(bus_error));
        vTaskDelete(NULL);
        return;
    }
    /* El dispositivo se crea una vez; si el sensor falta, se recupera con este mismo handle. */
    esp_err_t setup_error = bmp280_init(&sensor, bus, SENSOR_ADDR);
    ready = setup_error == ESP_OK;
    if (ready) ESP_LOGI(TAG, "chip_id=0x%02X", sensor.chip_id);
    if (sensor.dev == NULL) {
        publish(setup_error, 0, 0);
        vTaskDelete(NULL);
        return;
    }
    oled_t oled = {0};
    uint32_t ciclos_sin_oled = 0U;
    TickType_t next = xTaskGetTickCount();
    /* Tarea RTOS permanente: toda espera I2C es acotada y cada ciclo cede la CPU. */
    for (;;) {
        esp_err_t err = ESP_OK;
        if (err == ESP_OK && !ready) {
            err = bmp280_init(&sensor, bus, SENSOR_ADDR);
            ready = err == ESP_OK;
            if (ready) ESP_LOGI(TAG, "chip_id=0x%02X", sensor.chip_id);
        }
        int32_t centi = 0;
        if (err == ESP_OK) err = bmp280_read_temp_centi(&sensor, &centi);
        publish(err, centi, sensor.chip_id);
        if (err == ESP_OK) control_post_temperature(centi);   /* entrega la lectura al control */
        if (err == ESP_OK) {
            int32_t magnitude = centi < 0 ? -centi : centi;
            ESP_LOGI(TAG, "temperatura=%s%"PRId32".%02"PRId32" C; heap=%"PRIu32,
                     centi < 0 ? "-" : "", magnitude / 100, magnitude % 100,
                     esp_get_free_heap_size());
        } else {
            ESP_LOGW(TAG, "sensor: %s", esp_err_to_name(err));
            ready = false; /* En el proximo ciclo se relee ID y calibracion, reutilizando el handle. */
        }
        actualizar_pantalla(&oled, bus, err, centi, &ciclos_sin_oled);
        if (xTaskDelayUntil(&next, pdMS_TO_TICKS(SAMPLE_MS)) != pdTRUE) {
            ESP_LOGW(TAG, "sample deadline missed");
            vTaskDelay(pdMS_TO_TICKS(1U));
            next = xTaskGetTickCount();
        }
    }
}

static esp_err_t page_get(httpd_req_t *req)
{
    esp_err_t err = httpd_resp_set_type(req, "text/html; charset=utf-8");
    if (err != ESP_OK) return err;
    err = httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    if (err != ESP_OK) return err;
    return httpd_resp_send(req, (const char *)WEB_PAGE, WEB_PAGE_LEN);
}

static esp_err_t temp_get(httpd_req_t *req)
{
    char value[24] = "null";
    char age_text[32] = "null";
    char tubo_text[24] = "null";
    char body[900];
    const control_info_t ctrl = control_info();   /* estado de la FSM, sin tomar el mutex del sensor */
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) != pdTRUE) {
        esp_err_t status_error = httpd_resp_set_status(req, "503 Service Unavailable");
        if (status_error != ESP_OK) return status_error;
        return httpd_resp_send(req, "busy", HTTPD_RESP_USE_STRLEN);
    }
    const int64_t uptime = now_ms();
    const bool has = s_data.has_sample;
    const int64_t age = has ? uptime - s_data.sampled_ms : -1;
    const bool valid = has && s_data.error == ESP_OK && age >= 0 && age <= STALE_MS;
    const char *status = s_data.error == ESP_ERR_NOT_FINISHED ? "starting" :
        s_data.error != ESP_OK ? "sensor_error" : !valid ? "stale" : "ok";
    const int64_t tubo_age = s_data.tubo_has ? uptime - s_data.tubo_ms : -1;
    const bool tubo_valid = s_data.tubo_has && s_data.tubo_error == ESP_OK &&
                            tubo_age >= 0 && tubo_age <= STALE_MS;
    const char *tubo_status = s_data.tubo_error == ESP_ERR_NOT_FINISHED ? "starting" :
        s_data.tubo_error == ESP_ERR_NOT_FOUND ? "abierta" :
        s_data.tubo_error != ESP_OK ? "sensor_error" : !tubo_valid ? "stale" : "ok";
    if (tubo_valid) (void)snprintf(tubo_text, sizeof tubo_text, "%"PRId32, s_data.tubo_centi);
    int value_len = valid ? snprintf(value, sizeof value, "%"PRId32, s_data.centi) : 4;
    int age_len = has ? snprintf(age_text, sizeof age_text, "%"PRId64, age) : 4;
    if (value_len < 0 || (size_t)value_len >= sizeof value ||
        age_len < 0 || (size_t)age_len >= sizeof age_text) {
        if (xSemaphoreGive(s_lock) != pdTRUE) ESP_LOGE(TAG, "mutex release failed");
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "format error");
    }
    int count = snprintf(body, sizeof body,
        "{\"boot_id\":\"%08"PRIx32"\",\"status\":\"%s\",\"valid\":%s,"
        "\"temperature_centi\":%s,\"age_ms\":%s,\"sample_ms\":%"PRId64","
        "\"uptime_ms\":%"PRId64",\"sequence\":%"PRIu32",\"errors\":%"PRIu32","
        "\"chip_id\":%u,\"error_code\":%d,\"free_heap\":%"PRIu32",\"period_ms\":%u,"
        "\"estado\":\"%s\",\"sp_on_centi\":%"PRId32",\"sp_off_centi\":%"PRId32","
        "\"tubo_valid\":%s,\"tubo_status\":\"%s\",\"tubo_centi\":%s,\"tubo_errors\":%"PRIu32","
        "\"offset_centi\":%"PRId32",\"delta_centi\":%"PRId32",\"control\":\"diferencia\"}",
        s_boot, status, valid ? "true" : "false", value, age_text,
        s_data.sampled_ms, uptime, s_data.sequence, s_data.errors,
        (unsigned)s_data.chip, (int)s_data.error, esp_get_free_heap_size(), SAMPLE_MS,
        fsm_nombre(ctrl.estado), ctrl.sp_on, ctrl.sp_off,
        tubo_valid ? "true" : "false", tubo_status, tubo_text, s_data.tubo_errors,
        ctrl.offset_centi, ctrl.delta_centi);
    if (xSemaphoreGive(s_lock) != pdTRUE) ESP_LOGE(TAG, "mutex release failed");
    if (count < 0 || (size_t)count >= sizeof body)
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "JSON overflow");
    esp_err_t err = httpd_resp_set_type(req, "application/json");
    if (err != ESP_OK) return err;
    err = httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    if (err != ESP_OK) return err;
    return httpd_resp_send(req, body, count);
}

static void start_network(void)
{
    /* No se borra la particion NVS en silencio si falla la inicializacion. */
    ESP_ERROR_CHECK(nvs_flash_init());
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_t *netif = esp_netif_create_default_wifi_ap();
    if (netif == NULL) { ESP_LOGE(TAG, "No AP netif"); abort(); }
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    wifi_config_t config = { .ap = {
        .ssid = AP_SSID, .ssid_len = sizeof(AP_SSID) - 1,
        .password = AP_PASS, .channel = 6, .max_connection = 3,
        .authmode = WIFI_AUTH_WPA2_PSK,
    }};
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &config));
    ESP_ERROR_CHECK(esp_wifi_start());
    esp_netif_ip_info_t ip;
    ESP_ERROR_CHECK(esp_netif_get_ip_info(netif, &ip));
    ESP_LOGI(TAG, "Wi-Fi: %s | abrir http://"IPSTR, AP_SSID, IP2STR(&ip.ip));
    httpd_handle_t server = NULL;
    httpd_config_t http = HTTPD_DEFAULT_CONFIG();
    http.lru_purge_enable = true;
    ESP_ERROR_CHECK(httpd_start(&server, &http));
    const httpd_uri_t page = { .uri = "/", .method = HTTP_GET, .handler = page_get };
    const httpd_uri_t api = { .uri = "/api/temp", .method = HTTP_GET, .handler = temp_get };
    ESP_ERROR_CHECK(httpd_register_uri_handler(server, &page));
    ESP_ERROR_CHECK(httpd_register_uri_handler(server, &api));
}

void app_main(void)
{
    s_boot = esp_random();
    s_lock = xSemaphoreCreateMutex();
    if (s_lock == NULL) { ESP_LOGE(TAG, "No mutex"); return; }
    /* El control parte antes que el sensor para que la cola ya exista. */
    const esp_err_t ctrl_err = control_start();
    if (ctrl_err != ESP_OK) { ESP_LOGE(TAG, "control: %s", esp_err_to_name(ctrl_err)); return; }
    if (xTaskCreate(sensor_task, "temperature", 6144, NULL, 5, NULL) != pdPASS) {
        ESP_LOGE(TAG, "No sensor task"); return;
    }
    if (xTaskCreate(termocupla_task, "termocupla", 4096, NULL, 5, NULL) != pdPASS) {
        ESP_LOGE(TAG, "No termocupla task"); return;
    }
    start_network();
}
