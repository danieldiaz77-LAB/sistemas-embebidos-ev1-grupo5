#ifndef BOARD_PINS_H
#define BOARD_PINS_H

/*
 * Unico lugar del proyecto con numeros de pin.
 * Sirve para la SparkFun ESP32 Thing Plus (prototipo del hito 2) y para la
 * ESP32 DevKit de 38 pines con USB-C (prototipo del hito 3): los numeros de GPIO son
 * los mismos; solo cambia lo serigrafiado en la placa (en la DevKit dice "G14", "G25"...).
 * Criterios de eleccion:
 *  - Sin pines de arranque (strapping): 0, 2, 5, 12 y 15.
 *  - GPIO32-39 (ADC1) quedan libres para entradas analogicas futuras;
 *    el ADC2 (25 y 26 incluidos) no sirve como analogico con Wi-Fi activo,
 *    pero si como digital: por eso la termocupla usa 25 y 26.
 *  - GPIO34-39 son solo entrada y no tienen pull-up interno.
 */
#include "driver/gpio.h"

/* Bus I2C compartido: BMP280 (temperatura ambiente) en 0x76 y pantalla OLED SSD1306 en 0x3C */
#define PIN_I2C_SDA     GPIO_NUM_21
#define PIN_I2C_SCL     GPIO_NUM_22

/* Bus SPI de solo lectura: MAX6675 con termocupla K (temperatura del tubo) */
#define PIN_TC_SCK      GPIO_NUM_14   /* reloj                                  */
#define PIN_TC_CS       GPIO_NUM_25   /* seleccion del chip (Thing Plus: "A1")  */
#define PIN_TC_SO       GPIO_NUM_26   /* dato hacia la ESP32 (Thing Plus: "A0") */

/* LEDs de estado, cada uno con resistencia en serie de 220 Ohm a GND */
#define PIN_LED_VERDE   GPIO_NUM_17   /* sistema operativo                     */
#define PIN_LED_ROJO    GPIO_NUM_27   /* emergencia o falla                    */

/* Boton de emergencia: a GND, con pull-up interno; al presionar, flanco de bajada */
#define PIN_BOTON       GPIO_NUM_16

/* Actuadores */
/* GPIO18 queda libre: el servo de la compuerta se retiro en el hito 3. */
#define PIN_VENTILADOR  GPIO_NUM_19   /* entrada IN del modulo de rele          */

/*
 * Nivel del pin que ENCIENDE el ventilador. Depende del rele de cada prototipo:
 *  - Hito 3 (Daniel): escudo de rele para Wemos D1 mini (rele JQC-3FF-S-Z de 5 V con
 *    transistor y diodo incluidos). Se usan solo 3 pines: 5V, GND y D1 -> GPIO19.
 *    Activo en alto: 1 = rele cerrado (gira). Al arrancar la placa con el pin en 0,
 *    el ventilador queda apagado. (Un modulo HW-803 con el jumper en "H" funciona igual.)
 *    LED amarillo entre GPIO19 y GND (con 220 Ohm): prende junto con el rele.
 *  - Hito 2 (Eduardo): modulo HL-52S, activo en bajo: cambiar a 0U.
 */
#ifndef VENTILADOR_NIVEL_ON
#define VENTILADOR_NIVEL_ON  1U
#endif

#endif
