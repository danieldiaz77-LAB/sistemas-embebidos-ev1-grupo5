#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "driver/gpio.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "board_pins.h"
#include "actuadores.h"
#include "fsm.h"
#include "control.h"

/* ---------- Parametros (ajustar aqui) ---------- */
#define COLA_LARGO        8        /* eventos que pueden esperar en la cola          */
#define PERIODO_LED_MS    250      /* despertar minimo de la tarea (parpadeo 2 Hz)   */
#define SIN_SENSOR_US     3000000  /* 3 s sin lecturas = FALLA                       */
#define ANTIRREBOTE_US    300000   /* pulsaciones a menos de 300 ms se ignoran       */
#define MUESTRAS_CALIB    5        /* pares tubo/ambiente para medir el offset         */
#define DELTA_ON_CENTI    500      /* enfria cuando el tubo supera al ambiente en 5 C  */
#define HISTERESIS_CENTI  50       /* deja de enfriar 0,50 C mas abajo (4,50 C)        */
#define PRIORIDAD_CONTROL 6        /* mayor que la del sensor (5)                     */

/* De donde viene una lectura (EV_TEMP). */
typedef enum { FUENTE_AMBIENTE = 0, FUENTE_TUBO } fuente_t;

/* Mensaje de la cola. Lo usan las tareas de los sensores (EV_TEMP) y la ISR del boton (EV_BOTON). */
typedef struct {
    fsm_evento_t tipo;
    fuente_t fuente;      /* solo para EV_TEMP: BMP280 o MAX6675   */
    int32_t temp_centi;   /* solo para EV_TEMP                     */
    int64_t t_us;         /* instante en que ocurrio (esp_timer)   */
} evento_msg_t;

static const char *const TAG = "CONTROL";
static QueueHandle_t s_cola;

/* Estado visible para la web. Lo escribe solo la tarea de control y lo lee el HTTP. */
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static control_info_t s_info = { .estado = FSM_INICIO };

/* ---------- Productores de eventos ---------- */

/* ISR del boton: corta. Solo anota la hora y avisa por la cola; no decide nada.
   Va AL FRENTE de la cola para que la emergencia no espere detras de lecturas. */
static void IRAM_ATTR isr_boton(void *arg)
{
    (void)arg;
    const evento_msg_t ev = { .tipo = EV_BOTON, .t_us = esp_timer_get_time() };
    BaseType_t despertar = pdFALSE;
    (void)xQueueSendToFrontFromISR(s_cola, &ev, &despertar);
    /* Si la ISR desperto una tarea de mayor prioridad, se cambia a ella al salir. */
    if (despertar == pdTRUE) portYIELD_FROM_ISR();
}

static void encolar_lectura(fuente_t fuente, int32_t centi)
{
    if (s_cola == NULL) return;
    const evento_msg_t ev = { .tipo = EV_TEMP, .fuente = fuente, .temp_centi = centi,
                              .t_us = esp_timer_get_time() };
    /* Timeout 0: si la cola esta llena se descarta la lectura y el sensor no se bloquea. */
    if (xQueueSend(s_cola, &ev, 0) != pdTRUE) ESP_LOGW(TAG, "cola llena: lectura descartada");
}

void control_post_temperature(int32_t centi) { encolar_lectura(FUENTE_AMBIENTE, centi); }
void control_post_tubo(int32_t centi)        { encolar_lectura(FUENTE_TUBO, centi); }

/* ---------- Consumidor: la tarea de control (duena de la FSM y de los actuadores) ---------- */

static void publicar(fsm_estado_t estado, const fsm_limites_t *lim, int32_t offset, int32_t delta)
{
    taskENTER_CRITICAL(&s_mux);   /* seccion critica muy corta: 5 asignaciones */
    s_info.estado = estado;
    s_info.sp_on = lim->sp_on;
    s_info.sp_off = lim->sp_off;
    s_info.offset_centi = offset;
    s_info.delta_centi = delta;
    taskEXIT_CRITICAL(&s_mux);
}

control_info_t control_info(void)
{
    taskENTER_CRITICAL(&s_mux);
    const control_info_t copia = s_info;
    taskEXIT_CRITICAL(&s_mux);
    return copia;
}

/* Escribe en los pines lo que pide el estado. fase alterna cada 250 ms para el parpadeo. */
static void aplicar_salidas(fsm_estado_t estado, bool fase)
{
    const fsm_salidas_t s = fsm_salidas(estado);
    led_verde(s.verde == LED_ENCENDIDO || (s.verde == LED_PARPADEO && fase));
    led_rojo(s.rojo == LED_ENCENDIDO || (s.rojo == LED_PARPADEO && fase));
    ventilador(s.ventilador);
}

/* Media movil de 3 muestras: suaviza picos aislados. Una por sensor. */
typedef struct {
    int32_t ventana[3];
    int indice;
    int usadas;
} media_t;

static int32_t filtrar(media_t *m, int32_t nueva)
{
    m->ventana[m->indice] = nueva;
    m->indice = (m->indice + 1) % 3;
    if (m->usadas < 3) m->usadas++;
    int32_t suma = 0;
    for (int i = 0; i < m->usadas; i++) suma += m->ventana[i];
    return suma / m->usadas;
}

/*
 * Hito 3: control por DIFERENCIA de temperatura.
 *   delta = T_tubo - T_ambiente - offset
 * El offset se mide en INICIO, con el tubo sin calentar (los dos sensores en el mismo aire):
 * corrige que la termocupla y el BMP280 no marcan exactamente lo mismo (la termocupla
 * puede errar un par de grados). La FSM no cambia: recibe delta como "temperatura" y
 * umbrales de delta (sp_on = 5,00 C, sp_off = 4,50 C).
 */
static void control_task(void *arg)
{
    (void)arg;
    fsm_estado_t estado = FSM_INICIO;
    fsm_limites_t lim = { 0, 0 };
    media_t m_amb = {0}, m_tubo = {0};
    int32_t suma_calib = 0;
    int n_calib = 0;
    int32_t offset = 0;
    int32_t t_amb = 0;               /* ultima temperatura ambiente filtrada           */
    bool hay_amb = false;
    const int64_t arranque = esp_timer_get_time();
    int64_t ultimo_amb_us = arranque;
    int64_t ultimo_tubo_us = arranque;
    int64_t ultimo_boton_us = 0;
    int32_t t_ultima = 0;            /* ultima diferencia corregida: decide el rearme  */
    bool fase = false;

    aplicar_salidas(estado, fase);   /* INICIO: ambos LEDs encendidos (prueba de lampara) */

    for (;;) {
        evento_msg_t ev;
        /* La tarea duerme aqui hasta que llega un evento o pasan 250 ms. */
        const bool hay = xQueueReceive(s_cola, &ev, pdMS_TO_TICKS(PERIODO_LED_MS)) == pdTRUE;
        const int64_t ahora = esp_timer_get_time();
        const fsm_estado_t antes = estado;
        bool nuevo_delta = false;

        if (hay && ev.tipo == EV_BOTON) {
            /* Antirrebote por tiempo: un contacto mecanico genera varios flancos. */
            if (ev.t_us - ultimo_boton_us >= ANTIRREBOTE_US) {
                ultimo_boton_us = ev.t_us;
                estado = fsm_paso(estado, EV_BOTON, t_ultima, &lim);
            }
        } else if (hay && ev.tipo == EV_TEMP && ev.fuente == FUENTE_AMBIENTE) {
            ultimo_amb_us = ahora;
            t_amb = filtrar(&m_amb, ev.temp_centi);
            hay_amb = true;
        } else if (hay && ev.tipo == EV_TEMP && ev.fuente == FUENTE_TUBO) {
            ultimo_tubo_us = ahora;
            const int32_t t_tubo = filtrar(&m_tubo, ev.temp_centi);
            const bool amb_ok = hay_amb && (ahora - ultimo_amb_us <= SIN_SENSOR_US);
            if (!amb_ok) {
                /* Sin ambiente no hay diferencia que calcular: la vigilancia decide abajo. */
            } else if (n_calib < MUESTRAS_CALIB) {
                /* Calibra con las primeras lecturas, aunque se haya pulsado el boton en INICIO. */
                suma_calib += ev.temp_centi - t_amb;
                n_calib++;
                ESP_LOGI(TAG, "calibrando offset tubo-ambiente %d/%d", n_calib, MUESTRAS_CALIB);
                if (n_calib == MUESTRAS_CALIB) {
                    offset = suma_calib / MUESTRAS_CALIB;
                    lim.sp_on = DELTA_ON_CENTI;
                    lim.sp_off = DELTA_ON_CENTI - HISTERESIS_CENTI;
                    t_ultima = 0;
                    ESP_LOGI(TAG, "offset=%.2f C | enfria con delta >= %.2f C, para con <= %.2f C",
                             offset / 100.0, lim.sp_on / 100.0, lim.sp_off / 100.0);
                    estado = fsm_paso(estado, EV_LISTO, 0, &lim);
                    nuevo_delta = true;
                }
            } else {
                const int32_t delta = t_tubo - t_amb - offset;
                t_ultima = delta;
                nuevo_delta = true;
                estado = fsm_paso(estado, EV_TEMP, delta, &lim);
                ESP_LOGI(TAG, "tubo=%.2f amb=%.2f delta=%.2f C | %s",
                         t_tubo / 100.0, t_amb / 100.0, delta / 100.0, fsm_nombre(estado));
            }
        }

        /* Vigilancia de AMBOS sensores: se revisa en cada despertar, haya llegado evento o no. */
        if (ahora - ultimo_amb_us > SIN_SENSOR_US || ahora - ultimo_tubo_us > SIN_SENSOR_US) {
            estado = fsm_paso(estado, EV_SIN_SENSOR, 0, &lim);
        }

        /* Parpadeo: la fase cambia cada 250 ms, medida con el reloj y no con contadores. */
        fase = ((ahora / 1000) / PERIODO_LED_MS) % 2 == 0;
        aplicar_salidas(estado, fase);

        if (estado != antes) {
            ESP_LOGW(TAG, "%s -> %s", fsm_nombre(antes), fsm_nombre(estado));
            if (antes == FSM_EMERGENCIA || antes == FSM_FALLA) {
                /* Evidencia del punto de decision: con que diferencia se eligio el destino. */
                ESP_LOGI(TAG, "retoma con delta=%.2f C (SP_off=%.2f C)", t_ultima / 100.0, lim.sp_off / 100.0);
            }
            if (estado == FSM_EMERGENCIA) {
                /* Evidencia de tiempo real: cuanto tardo desde la ISR hasta apagar actuadores. */
                ESP_LOGW(TAG, "latencia boton -> actuadores = %lld us",
                         (long long)(esp_timer_get_time() - ultimo_boton_us));
            }
        }
        if (estado != antes || nuevo_delta) publicar(estado, &lim, offset, t_ultima);
    }
}

esp_err_t control_start(void)
{
    s_cola = xQueueCreate(COLA_LARGO, sizeof(evento_msg_t));
    if (s_cola == NULL) return ESP_ERR_NO_MEM;

    esp_err_t err = actuadores_init();
    if (err != ESP_OK) return err;

    /* Boton: entrada con pull-up interno; interrupcion en flanco de bajada (al presionar). */
    const gpio_config_t boton = {
        .pin_bit_mask = 1ULL << PIN_BOTON,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_NEGEDGE,
    };
    err = gpio_config(&boton);
    if (err != ESP_OK) return err;
    err = gpio_install_isr_service(0);
    if (err != ESP_OK) return err;
    err = gpio_isr_handler_add(PIN_BOTON, isr_boton, NULL);
    if (err != ESP_OK) return err;

    if (xTaskCreate(control_task, "control", 4096, NULL, PRIORIDAD_CONTROL, NULL) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}
