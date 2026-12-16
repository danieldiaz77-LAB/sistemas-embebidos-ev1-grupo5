#ifndef FSM_H
#define FSM_H

#include <stdbool.h>
#include <stdint.h>

/*
 * Maquina de estados (FSM) del lazo de temperatura.
 * Capa de aplicacion en C puro: no usa ESP-IDF ni FreeRTOS, solo decide.
 * Por eso se prueba en el PC (tests/fsm_host.c) antes de cargarla en la placa (SIL).
 * Temperaturas en centesimas de grado (2250 = 22,50 C), igual que el driver.
 */

typedef enum {
    FSM_INICIO = 0,   /* prueba de lampara + calibracion del ambiente      */
    FSM_OPERANDO,     /* temperatura bajo el setpoint: ventilador apagado  */
    FSM_ENFRIANDO,    /* temperatura alta: ventilador ON, compuerta abierta */
    FSM_EMERGENCIA,   /* boton presionado: todo apagado, ENCLAVADO          */
    FSM_FALLA,        /* sin lecturas del sensor: todo apagado              */
    FSM_NUM_ESTADOS
} fsm_estado_t;

typedef enum {
    EV_LISTO = 0,     /* termino la calibracion del ambiente               */
    EV_TEMP,          /* llego una lectura valida (valor en temp_centi)     */
    EV_BOTON,         /* pulsacion del boton (ya filtrada de rebotes)       */
    EV_SIN_SENSOR,    /* paso el tiempo maximo sin lecturas                 */
} fsm_evento_t;

/* Setpoint con histeresis: se enciende en sp_on y se apaga recien en sp_off. */
typedef struct {
    int32_t sp_on;
    int32_t sp_off;   /* debe ser menor que sp_on */
} fsm_limites_t;

typedef enum { LED_APAGADO = 0, LED_ENCENDIDO, LED_PARPADEO } led_modo_t;

/* Lo que cada estado exige a las salidas. */
typedef struct {
    led_modo_t verde;
    led_modo_t rojo;
    bool ventilador;
    uint32_t servo_grados;   /* 0 = compuerta cerrada, 90 = abierta */
} fsm_salidas_t;

/* Transicion: estado actual + evento -> estado siguiente.
   temp_centi se usa en EV_TEMP (la lectura) y en EV_BOTON (la ultima temperatura
   filtrada, para decidir a donde volver al rearmar). */
fsm_estado_t fsm_paso(fsm_estado_t actual, fsm_evento_t ev, int32_t temp_centi,
                      const fsm_limites_t *lim);

/* Salidas de un estado (acciones de Moore: dependen solo del estado). */
fsm_salidas_t fsm_salidas(fsm_estado_t estado);

const char *fsm_nombre(fsm_estado_t estado);

#endif
