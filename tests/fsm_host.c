/*
 * Pruebas SIL de la FSM: corren en el PC, sin placa.
 * Desde la raiz del repo:
 *   gcc -std=c11 -Wall -Wextra -Werror -Imain tests/fsm_host.c main/fsm.c -o /tmp/fsm_host && /tmp/fsm_host
 */
#include <stdio.h>
#include "fsm.h"

static int s_total = 0;
static int s_fallas = 0;

#define VERIFICAR(cond, msg) do { s_total++; \
    if (!(cond)) { s_fallas++; printf("FALLA: %s (linea %d)\n", msg, __LINE__); } } while (0)

/* Ambiente 22,00 C -> ventilador ON en 23,50 C y OFF en 23,00 C */
static const fsm_limites_t LIM = { .sp_on = 2350, .sp_off = 2300 };

int main(void)
{
    fsm_estado_t s;

    /* 1. Arranque */
    VERIFICAR(fsm_paso(FSM_INICIO, EV_TEMP, 2200, &LIM) == FSM_INICIO, "INICIO espera la calibracion");
    VERIFICAR(fsm_paso(FSM_INICIO, EV_LISTO, 0, &LIM) == FSM_OPERANDO, "INICIO -> OPERANDO al calibrar");

    /* 2. Lazo cerrado con histeresis */
    s = fsm_paso(FSM_OPERANDO, EV_TEMP, 2349, &LIM);
    VERIFICAR(s == FSM_OPERANDO, "23,49 C: sigue OPERANDO");
    s = fsm_paso(s, EV_TEMP, 2350, &LIM);
    VERIFICAR(s == FSM_ENFRIANDO, "23,50 C: ENFRIANDO");
    s = fsm_paso(s, EV_TEMP, 2320, &LIM);
    VERIFICAR(s == FSM_ENFRIANDO, "23,20 C: histeresis, sigue ENFRIANDO");
    s = fsm_paso(s, EV_TEMP, 2300, &LIM);
    VERIFICAR(s == FSM_OPERANDO, "23,00 C: vuelve a OPERANDO");

    /* 3. Emergencia desde cualquier estado activo, y enclavamiento */
    VERIFICAR(fsm_paso(FSM_INICIO, EV_BOTON, 0, &LIM) == FSM_EMERGENCIA, "boton en INICIO");
    VERIFICAR(fsm_paso(FSM_OPERANDO, EV_BOTON, 0, &LIM) == FSM_EMERGENCIA, "boton en OPERANDO");
    VERIFICAR(fsm_paso(FSM_ENFRIANDO, EV_BOTON, 0, &LIM) == FSM_EMERGENCIA, "boton en ENFRIANDO");
    VERIFICAR(fsm_paso(FSM_FALLA, EV_BOTON, 0, &LIM) == FSM_EMERGENCIA, "boton en FALLA");
    VERIFICAR(fsm_paso(FSM_EMERGENCIA, EV_TEMP, 2200, &LIM) == FSM_EMERGENCIA, "enclavado: lectura fria no libera");
    VERIFICAR(fsm_paso(FSM_EMERGENCIA, EV_TEMP, 2600, &LIM) == FSM_EMERGENCIA, "enclavado: lectura caliente no prende nada");
    VERIFICAR(fsm_paso(FSM_EMERGENCIA, EV_SIN_SENSOR, 0, &LIM) == FSM_EMERGENCIA, "falla no desenclava");

    /* 3b. Rearme: decide con la temperatura actual (SP_on 23,50 / SP_off 23,00) */
    VERIFICAR(fsm_paso(FSM_EMERGENCIA, EV_BOTON, 2600, &LIM) == FSM_ENFRIANDO, "rearme 26,00 C (sobre SP_on) -> ENFRIANDO");
    VERIFICAR(fsm_paso(FSM_EMERGENCIA, EV_BOTON, 2320, &LIM) == FSM_ENFRIANDO, "rearme 23,20 C (en la banda) -> ENFRIANDO");
    VERIFICAR(fsm_paso(FSM_EMERGENCIA, EV_BOTON, 2301, &LIM) == FSM_ENFRIANDO, "rearme 23,01 C (justo sobre SP_off) -> ENFRIANDO");
    VERIFICAR(fsm_paso(FSM_EMERGENCIA, EV_BOTON, 2300, &LIM) == FSM_OPERANDO, "rearme 23,00 C (= SP_off) -> OPERANDO");
    VERIFICAR(fsm_paso(FSM_EMERGENCIA, EV_BOTON, 2200, &LIM) == FSM_OPERANDO, "rearme 22,00 C -> OPERANDO");
    const fsm_limites_t sin_calibrar = { 0, 0 };
    VERIFICAR(fsm_paso(FSM_EMERGENCIA, EV_BOTON, 2200, &sin_calibrar) == FSM_INICIO, "rearme sin setpoint -> INICIO");
    /* El caso que observo el profe: estaba ENFRIANDO, emergencia, rearme dentro de la banda */
    s = fsm_paso(FSM_ENFRIANDO, EV_BOTON, 0, &LIM);
    s = fsm_paso(s, EV_TEMP, 2320, &LIM);
    s = fsm_paso(s, EV_BOTON, 2320, &LIM);
    VERIFICAR(s == FSM_ENFRIANDO, "ENFRIANDO -> EMERGENCIA -> rearme en la banda: sigue enfriando");
    s = fsm_paso(s, EV_TEMP, 2300, &LIM);
    VERIFICAR(s == FSM_OPERANDO, "...y al llegar a SP_off vuelve a OPERANDO");

    /* 4. Falla del sensor */
    VERIFICAR(fsm_paso(FSM_OPERANDO, EV_SIN_SENSOR, 0, &LIM) == FSM_FALLA, "OPERANDO -> FALLA");
    VERIFICAR(fsm_paso(FSM_ENFRIANDO, EV_SIN_SENSOR, 0, &LIM) == FSM_FALLA, "ENFRIANDO -> FALLA");
    VERIFICAR(fsm_paso(FSM_INICIO, EV_SIN_SENSOR, 0, &LIM) == FSM_FALLA, "INICIO -> FALLA");
    VERIFICAR(fsm_paso(FSM_FALLA, EV_SIN_SENSOR, 0, &LIM) == FSM_FALLA, "FALLA se mantiene");
    VERIFICAR(fsm_paso(FSM_FALLA, EV_TEMP, 2200, &LIM) == FSM_OPERANDO, "sensor vuelve frio -> OPERANDO");
    VERIFICAR(fsm_paso(FSM_FALLA, EV_TEMP, 2320, &LIM) == FSM_ENFRIANDO, "sensor vuelve en la banda -> ENFRIANDO");
    VERIFICAR(fsm_paso(FSM_FALLA, EV_TEMP, 2600, &LIM) == FSM_ENFRIANDO, "sensor vuelve caliente -> ENFRIANDO");

    /* 5. Entradas invalidas: lado seguro */
    const fsm_limites_t malos = { .sp_on = 2300, .sp_off = 2350 };
    VERIFICAR(fsm_paso(FSM_INICIO, EV_LISTO, 0, &malos) == FSM_FALLA, "limites incoherentes al calibrar");
    VERIFICAR(fsm_paso(FSM_OPERANDO, EV_TEMP, 2200, NULL) == FSM_FALLA, "limites NULL");
    VERIFICAR(fsm_paso(FSM_FALLA, EV_TEMP, 2200, &malos) == FSM_FALLA, "no sale de FALLA sin limites");
    VERIFICAR(fsm_paso((fsm_estado_t)99, EV_TEMP, 2200, &LIM) == FSM_FALLA, "estado corrupto -> FALLA");

    /* 6. Salidas: el ventilador solo funciona en ENFRIANDO; el rojo solo en estados de parada */
    for (int i = 0; i < FSM_NUM_ESTADOS; i++) {
        const fsm_salidas_t o = fsm_salidas((fsm_estado_t)i);
        VERIFICAR(o.ventilador == (i == FSM_ENFRIANDO), fsm_nombre((fsm_estado_t)i));
        VERIFICAR((o.servo_grados == 90U) == (i == FSM_ENFRIANDO), "servo abierto solo en ENFRIANDO");
    }
    VERIFICAR(fsm_salidas(FSM_EMERGENCIA).rojo == LED_ENCENDIDO, "EMERGENCIA: rojo fijo");
    VERIFICAR(fsm_salidas(FSM_EMERGENCIA).verde == LED_APAGADO, "EMERGENCIA: verde apagado");
    VERIFICAR(fsm_salidas((fsm_estado_t)99).ventilador == false, "estado corrupto apaga el ventilador");

    printf("%d/%d pruebas OK\n", s_total - s_fallas, s_total);
    return s_fallas == 0 ? 0 : 1;
}
