#include <stdio.h>
#include "pantalla.h"

/*
 * Distribucion de la pantalla (128 x 64 px):
 *   y  0..9   barra invertida con el estado de la FSM
 *   y 13..28  TUBO en grande (escala 2)
 *   y 33      AMB
 *   y 43      DT (delta) y el umbral de enfriamiento
 *   y 54      estado del ventilador, o la indicacion para salir del estado
 * '*' se dibuja como el simbolo de grado.
 */

const char *pantalla_temp(char *buf, unsigned n, int32_t centi, bool con_signo)
{
    /* Redondeo a decimas, simetrico para negativos. */
    const int32_t dec = centi >= 0 ? (centi + 5) / 10 : (centi - 5) / 10;
    const int32_t mag = dec < 0 ? -dec : dec;
    const char *signo = dec < 0 ? "-" : (con_signo ? "+" : "");
    (void)snprintf(buf, n, "%s%ld.%ld", signo, (long)(mag / 10), (long)(mag % 10));
    return buf;
}

static void linea_valor(oled_fb_t *fb, int y, const char *etiqueta, const char *valor)
{
    (void)oled_texto(fb, 0, y, etiqueta, 1, false);
    (void)oled_texto(fb, 36, y, valor, 1, false);
}

void pantalla_dibujar(oled_fb_t *fb, const pantalla_datos_t *d)
{
    char a[16], b[40], linea[40];
    oled_limpiar(fb);

    /* Barra de estado */
    oled_rect_lleno(fb, 0, 0, OLED_ANCHO, 10, true);
    const char *titulo = d->calibrando ? "CALIBRANDO" : fsm_nombre(d->estado);
    (void)oled_texto(fb, 2, 1, titulo, 1, true);
    (void)oled_texto(fb, OLED_ANCHO - 2 - oled_ancho_texto("G5", 1), 1, "G5", 1, true);

    /* Tubo en grande */
    (void)oled_texto(fb, 0, 17, "TUBO", 1, false);
    if (d->tubo_ok) {
        (void)snprintf(b, sizeof b, "%s*C", pantalla_temp(a, sizeof a, d->tubo_centi, false));
    } else {
        (void)snprintf(b, sizeof b, "--.-");
    }
    (void)oled_texto(fb, 34, 13, b, 2, false);

    /* Ambiente */
    if (d->amb_ok) {
        (void)snprintf(b, sizeof b, "%s*C", pantalla_temp(a, sizeof a, d->amb_centi, false));
    } else {
        (void)snprintf(b, sizeof b, "SIN DATO");
    }
    linea_valor(fb, 33, "AMB", b);

    /* Delta y umbral */
    if (d->tubo_abierta) {
        linea_valor(fb, 43, "DT", "TC ABIERTA");
    } else if (d->calibrando || !d->tubo_ok || !d->amb_ok) {
        linea_valor(fb, 43, "DT", "--.-");
    } else {
        (void)snprintf(b, sizeof b, "%s*C", pantalla_temp(a, sizeof a, d->delta_centi, true));
        linea_valor(fb, 43, "DT", b);
        char u[16];
        (void)snprintf(linea, sizeof linea, ">%s", pantalla_temp(u, sizeof u, d->sp_on_centi, false));
        (void)oled_texto(fb, OLED_ANCHO - oled_ancho_texto(linea, 1), 43, linea, 1, false);
    }

    /* Ultima linea: actuadores, o que hacer para salir del estado */
    if (d->estado == FSM_EMERGENCIA) {
        (void)snprintf(linea, sizeof linea, "BOTON = REARMAR");
    } else if (d->estado == FSM_FALLA) {
        (void)snprintf(linea, sizeof linea, "REVISAR SENSORES");
    } else {
        (void)snprintf(linea, sizeof linea, "VENTILADOR %s", d->ventilador ? "ON" : "OFF");
    }
    (void)oled_texto(fb, 0, 54, linea, 1, false);
}
