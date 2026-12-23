#ifndef BOARD_PINS_H
#define BOARD_PINS_H

/*
 * Unico lugar del proyecto con numeros de pin (SparkFun ESP32 Thing Plus).
 * Criterios de eleccion:
 *  - Sin pines de arranque (strapping): 0, 2, 5, 12 y 15.
 *  - GPIO32-39 (ADC1) quedan libres para entradas analogicas futuras;
 *    el ADC2 no se puede usar mientras el Wi-Fi esta activo.
 *  - GPIO34-39 son solo entrada y no tienen pull-up interno.
 */
#include "driver/gpio.h"

/* Bus I2C: BMP280 en la direccion 0x76 */
#define PIN_I2C_SDA     GPIO_NUM_21
#define PIN_I2C_SCL     GPIO_NUM_22

/* LEDs de estado, cada uno con resistencia en serie de 220 Ohm a GND */
#define PIN_LED_VERDE   GPIO_NUM_17   /* sistema operativo                     */
#define PIN_LED_ROJO    GPIO_NUM_27   /* emergencia o falla                    */

/* Boton de emergencia: a GND, con pull-up interno; al presionar, flanco de bajada */
#define PIN_BOTON       GPIO_NUM_16

/* Actuadores */
#define PIN_SERVO       GPIO_NUM_18   /* senal PWM 50 Hz del SG90 (compuerta)  */
#define PIN_VENTILADOR  GPIO_NUM_19   /* entrada IN1 del modulo de rele HL-52S   */

/* Nivel del pin que ENCIENDE el ventilador. El HL-52S se activa con nivel bajo:
   0 = rele cerrado (gira), 1 = rele abierto (detenido).
   Con un transistor o MOSFET en vez del rele, cambiar a 1. */
#define VENTILADOR_NIVEL_ON  0U

#endif
