/* Prueba en el PC (SIL) de la pantalla OLED: formato de numeros y dibujo de cada estado.
   gcc -Imain tests/oled_host.c main/pantalla.c main/oled_gfx.c main/fsm.c -o oled && ./oled
   Con un argumento (carpeta) guarda cada pantalla como imagen .pbm para mirarla. */
#include <stdio.h>
#include <string.h>
#include "pantalla.h"

static int fallas = 0, total = 0;

static void igual(const char *obtenido, const char *esperado, const char *caso)
{
    total++;
    if (strcmp(obtenido, esperado) != 0) {
        fallas++;
        printf("FALLA %s: '%s' (esperaba '%s')\n", caso, obtenido, esperado);
    }
}

static int pixeles(const oled_fb_t *fb)
{
    int n = 0;
    for (int i = 0; i < OLED_BYTES; i++) n += __builtin_popcount(fb->buf[i]);
    return n;
}

static void guardar(const oled_fb_t *fb, const char *carpeta, const char *nombre)
{
    if (carpeta == NULL) return;
    char ruta[256];
    snprintf(ruta, sizeof ruta, "%s/%s.pbm", carpeta, nombre);
    FILE *f = fopen(ruta, "w");
    if (f == NULL) return;
    fprintf(f, "P1\n%d %d\n", OLED_ANCHO, OLED_ALTO);
    for (int y = 0; y < OLED_ALTO; y++) {
        for (int x = 0; x < OLED_ANCHO; x++) {
            const int on = (fb->buf[(y / 8) * OLED_ANCHO + x] >> (y % 8)) & 1;
            fputc(on ? '1' : '0', f);
        }
        fputc('\n', f);
    }
    fclose(f);
}

int main(int argc, char **argv)
{
    const char *carpeta = argc > 1 ? argv[1] : NULL;
    char b[16];

    igual(pantalla_temp(b, sizeof b, 2754, false), "27.5", "redondeo hacia arriba");
    igual(pantalla_temp(b, sizeof b, 2744, false), "27.4", "redondeo hacia abajo");
    igual(pantalla_temp(b, sizeof b, 515, true), "+5.2", "delta positivo con signo");
    igual(pantalla_temp(b, sizeof b, -337, true), "-3.4", "delta negativo");
    igual(pantalla_temp(b, sizeof b, -4, true), "+0.0", "casi cero");
    igual(pantalla_temp(b, sizeof b, 0, false), "0.0", "cero");
    igual(pantalla_temp(b, sizeof b, 10050, false), "100.5", "tres cifras");

    oled_fb_t fb;
    const pantalla_datos_t casos[] = {
        { .estado = FSM_INICIO, .calibrando = true, .amb_ok = true, .amb_centi = 2748,
          .tubo_ok = true, .tubo_centi = 2900 },
        { .estado = FSM_OPERANDO, .amb_ok = true, .amb_centi = 2746, .tubo_ok = true,
          .tubo_centi = 3241, .delta_centi = 348, .sp_on_centi = 500 },
        { .estado = FSM_ENFRIANDO, .amb_ok = true, .amb_centi = 2745, .tubo_ok = true,
          .tubo_centi = 3408, .delta_centi = 515, .sp_on_centi = 500, .ventilador = true },
        { .estado = FSM_EMERGENCIA, .amb_ok = true, .amb_centi = 2782, .tubo_ok = true,
          .tubo_centi = 2733, .delta_centi = 3, .sp_on_centi = 500 },
        { .estado = FSM_FALLA, .amb_ok = true, .amb_centi = 2780, .tubo_abierta = true,
          .sp_on_centi = 500 },
    };
    const char *nombres[] = { "inicio", "operando", "enfriando", "emergencia", "falla" };
    for (unsigned i = 0; i < sizeof casos / sizeof casos[0]; i++) {
        pantalla_dibujar(&fb, &casos[i]);
        total++;
        /* La barra de estado siempre se ve: al menos 128*10 px menos las letras. */
        if (pixeles(&fb) < 600) { fallas++; printf("FALLA pantalla %s casi vacia\n", nombres[i]); }
        guardar(&fb, carpeta, nombres[i]);
    }

    /* Recorte: escribir fuera de la pantalla no debe tocar memoria ajena. */
    oled_limpiar(&fb);
    oled_pixel(&fb, -1, 0, true); oled_pixel(&fb, 128, 63, true); oled_pixel(&fb, 0, 64, true);
    (void)oled_texto(&fb, 120, 60, "ABC", 2, false);
    total++;
    if (fb.buf[0] != 0) { fallas++; printf("FALLA recorte\n"); }

    printf("%d/%d OK\n", total - fallas, total);
    return fallas == 0 ? 0 : 1;
}
