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
#define MUESTRAS_CALIB    5        /* lecturas para estimar el ambiente               */
#define OFFSET_SP_CENTI   150      /* setpoint = ambiente + 1,50 C                    */
#define HISTERESIS_CENTI  50       /* apaga 0,50 C bajo el setpoint                   */
#define PRIORIDAD_CONTROL 6        /* mayor que la del sensor (5)                     */

/* Mensaje de la cola. Lo usan la tarea del sensor (EV_TEMP) y la ISR del boton (EV_BOTON). */
typedef struct {
    fsm_evento_t tipo;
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

void control_post_temperature(int32_t centi)
{
    if (s_cola == NULL) return;
    const evento_msg_t ev = { .tipo = EV_TEMP, .temp_centi = centi, .t_us = esp_timer_get_time() };
    /* Timeout 0: si la cola esta llena se descarta la lectura y el sensor no se bloquea. */
    if (xQueueSend(s_cola, &ev, 0) != pdTRUE) ESP_LOGW(TAG, "cola llena: lectura descartada");
}

/* ---------- Consumidor: la tarea de control (duena de la FSM y de los actuadores) ---------- */

static void publicar(fsm_estado_t estado, const fsm_limites_t *lim)
{
    taskENTER_CRITICAL(&s_mux);   /* seccion critica muy corta: 3 asignaciones */
    s_info.estado = estado;
    s_info.sp_on = lim->sp_on;
    s_info.sp_off = lim->sp_off;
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

/* Media movil de 3 muestras: suaviza picos aislados del sensor. */
static int32_t filtrar(int32_t nueva)
{
    static int32_t ventana[3];
    static int indice = 0;
    static int usadas = 0;
    ventana[indice] = nueva;
    indice = (indice + 1) % 3;
    if (usadas < 3) usadas++;
    int32_t suma = 0;
    for (int i = 0; i < usadas; i++) suma += ventana[i];
    return suma / usadas;
}

static void control_task(void *arg)
{
    (void)arg;
    fsm_estado_t estado = FSM_INICIO;
    fsm_limites_t lim = { 0, 0 };
    int32_t suma_calib = 0;
    int n_calib = 0;
    int64_t ultima_lectura_us = esp_timer_get_time();
    int64_t ultimo_boton_us = 0;
    int32_t t_ultima = 0;            /* ultima temperatura filtrada: decide el rearme */
    uint32_t ultimo_servo = 0;
    bool fase = false;

    aplicar_salidas(estado, fase);   /* INICIO: ambos LEDs encendidos (prueba de lampara) */

    for (;;) {
        evento_msg_t ev;
        /* La tarea duerme aqui hasta que llega un evento o pasan 250 ms. */
        const bool hay = xQueueReceive(s_cola, &ev, pdMS_TO_TICKS(PERIODO_LED_MS)) == pdTRUE;
        const int64_t ahora = esp_timer_get_time();
        const fsm_estado_t antes = estado;

        if (hay && ev.tipo == EV_BOTON) {
            /* Antirrebote por tiempo: un contacto mecanico genera varios flancos. */
            if (ev.t_us - ultimo_boton_us >= ANTIRREBOTE_US) {
                ultimo_boton_us = ev.t_us;
                estado = fsm_paso(estado, EV_BOTON, t_ultima, &lim);
            }
        } else if (hay && ev.tipo == EV_TEMP) {
            ultima_lectura_us = ahora;
            /* Calibra con las primeras lecturas, aunque se haya pulsado el boton en INICIO. */
            if (n_calib < MUESTRAS_CALIB) {
                suma_calib += ev.temp_centi;
                n_calib++;
                ESP_LOGI(TAG, "calibrando ambiente %d/%d", n_calib, MUESTRAS_CALIB);
                if (n_calib == MUESTRAS_CALIB) {
                    const int32_t ambiente = suma_calib / MUESTRAS_CALIB;
                    t_ultima = ambiente;
                    lim.sp_on = ambiente + OFFSET_SP_CENTI;
                    lim.sp_off = lim.sp_on - HISTERESIS_CENTI;
                    ESP_LOGI(TAG, "ambiente=%.2f C | ventilador ON en %.2f C, OFF en %.2f C",
                             ambiente / 100.0, lim.sp_on / 100.0, lim.sp_off / 100.0);
                    estado = fsm_paso(estado, EV_LISTO, 0, &lim);
                }
            } else {
                const int32_t t = filtrar(ev.temp_centi);
                t_ultima = t;
                estado = fsm_paso(estado, EV_TEMP, t, &lim);
                ESP_LOGI(TAG, "T=%.2f C (filtrada) | %s", t / 100.0, fsm_nombre(estado));
            }
        }

        /* Vigilancia del sensor: se revisa en cada despertar, haya llegado evento o no. */
        if (ahora - ultima_lectura_us > SIN_SENSOR_US) {
            estado = fsm_paso(estado, EV_SIN_SENSOR, 0, &lim);
        }

        /* Parpadeo: la fase cambia cada 250 ms, medida con el reloj y no con contadores. */
        fase = ((ahora / 1000) / PERIODO_LED_MS) % 2 == 0;
        aplicar_salidas(estado, fase);

        /* El servo se mueve solo cuando cambia la posicion pedida (no en cada vuelta). */
        const uint32_t servo = fsm_salidas(estado).servo_grados;
        if (servo != ultimo_servo) {
            (void)servo_grados(servo);
            ultimo_servo = servo;
        }

        if (estado != antes) {
            ESP_LOGW(TAG, "%s -> %s", fsm_nombre(antes), fsm_nombre(estado));
            if (antes == FSM_EMERGENCIA || antes == FSM_FALLA) {
                /* Evidencia del punto de decision: con que temperatura se eligio el destino. */
                ESP_LOGI(TAG, "retoma con T=%.2f C (SP_off=%.2f C)", t_ultima / 100.0, lim.sp_off / 100.0);
            }
            if (estado == FSM_EMERGENCIA) {
                /* Evidencia de tiempo real: cuanto tardo desde la ISR hasta apagar actuadores. */
                ESP_LOGW(TAG, "latencia boton -> actuadores = %lld us",
                         (long long)(esp_timer_get_time() - ultimo_boton_us));
            }
            publicar(estado, &lim);
        }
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
