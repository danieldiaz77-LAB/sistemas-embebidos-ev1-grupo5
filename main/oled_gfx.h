#ifndef OLED_GFX_H
#define OLED_GFX_H

#include <stdbool.h>
#include <stdint.h>

/*
 * Dibujo en memoria para la pantalla de 128x64 (SSD1306).
 * C puro, sin ESP-IDF: se prueba en el PC (tests/oled_host.c) antes de cargarlo.
 * La imagen vive en un buffer de 1024 bytes: 8 "paginas" de 8 filas por 128 columnas;
 * cada byte es una columna de 8 pixeles (bit 0 = el de arriba), igual que la RAM del SSD1306.
 */

#define OLED_ANCHO   128
#define OLED_ALTO    64
#define OLED_BYTES   (OLED_ANCHO * OLED_ALTO / 8)

typedef struct {
    uint8_t buf[OLED_BYTES];
} oled_fb_t;

void oled_limpiar(oled_fb_t *fb);
void oled_pixel(oled_fb_t *fb, int x, int y, bool encendido);
void oled_rect_lleno(oled_fb_t *fb, int x, int y, int ancho, int alto, bool encendido);

/* Texto en mayusculas con fuente de 5x7 (6 px por caracter con el espacio).
   escala 1 = 6x8 px por letra, escala 2 = 12x16. invertido = letras apagadas sobre fondo
   encendido (para la barra de estado). Devuelve la x donde termina el texto. */
int oled_texto(oled_fb_t *fb, int x, int y, const char *texto, int escala, bool invertido);

/* Ancho en pixeles que ocuparia un texto (para centrar o alinear a la derecha). */
int oled_ancho_texto(const char *texto, int escala);

#endif
