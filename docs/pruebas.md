# Pruebas en la placa (HIL) – EV2

Registro de las pruebas hechas en el prototipo real: SparkFun ESP32 Thing Plus, ESP-IDF v6.0.3, rama `ev2-lazo-cerrado`. Las pruebas en el PC (SIL) están en `tests/fsm_host.c` (45 de 45 OK desde el 16-dic; antes 36 de 36).

## Resumen

| Prueba | Fecha | Resultado |
|---|---|---|
| Lectura del BMP280 y calibración del ambiente | 12-dic-2026 | ✅ `chip_id=0x58`, lectura cada 1 s, INICIO → OPERANDO |
| LEDs de estado (verde, rojo, amarillo) | 12-dic-2026 | ✅ Cada estado muestra sus LEDs según `fsm_salidas` |
| Lazo cerrado: calentar el sensor → ENFRIANDO → volver a OPERANDO | 12-dic-2026 | ✅ Con el servo y el LED amarillo como indicador del ventilador |
| Botón de emergencia: latencia, enclavamiento y rearme | 12-dic-2026 | ✅ 22 pulsaciones, latencia de 197 a 454 µs |
| Falla del sensor (sacar SDA) | Pendiente | — |
| Rearme con punto de decisión: caliente → ENFRIANDO; bajo SP_off → OPERANDO | 16-dic-2026 | ✅ 11 rearmes, todos al destino correcto (4 dentro de la banda de histéresis) |
| Ventilador real con transistor; tiempo de enfriamiento con y sin ventilador | Pendiente (falta transistor y diodo) | — |

## Prueba 1 – Latencia del botón de emergencia (12-dic-2026)

**Requerimiento NF1:** latencia botón → actuadores apagados menor a 50 ms.

**Cómo se mide:** la ISR del botón guarda `esp_timer_get_time()` (resolución de 1 µs) en el evento. La tarea `control` calcula la diferencia después de aplicar las salidas de EMERGENCIA (LEDs, ventilador y PWM del servo) y la imprime en el monitor serie. La impresión del log queda fuera de la medición.

**Resultado: 22 pulsaciones, todas registradas**

| Indicador | Valor |
|---|---|
| Mínimo | 197 µs |
| Mediana | 343 µs |
| Promedio | 345 µs |
| Percentil 90 | 434 µs |
| Máximo | 454 µs (0,45 ms) |
| Desviación estándar | 58 µs |
| Margen frente a NF1 (50 ms) | El peor caso queda unas 110 veces por debajo del límite |

Valores medidos (µs), en orden: 343, 323, 454, 399, 323, 399, 332, 316, 359, 197, 367, 327, 434, 347, 343, 283, 347, 439, 280, 355, 312, 311.

**Otros resultados de la misma prueba**

- 22 transiciones OPERANDO → EMERGENCIA y 21 rearmes EMERGENCIA → OPERANDO (la última quedó en EMERGENCIA). No se perdió ninguna pulsación ni hubo disparos falsos por rebote: las transiciones más cercanas están separadas por unos 320 ms, por encima del antirrebote de 300 ms.
- El periodo de muestreo se mantuvo en 1 s exacto (marcas de tiempo terminadas siempre en …573 ms) aunque el botón se apretaba sin parar: `xTaskDelayUntil` mantiene el periodo y la tarea `control` no le quita tiempo al sensor.
- La memoria libre se mantuvo estable en 204 292 bytes (una sola lectura de 204 096, transitoria): no hay fuga de memoria.
- En EMERGENCIA el sensor siguió midiendo y publicando, con los actuadores apagados.

**Interpretación**

- El tick de FreeRTOS es de 10 ms. Una latencia de 0,2–0,45 ms muestra que la tarea `control` despierta **inmediatamente después de la ISR**, gracias a `portYIELD_FROM_ISR` y a su prioridad (6), sin esperar el siguiente tick.
- La variación (197–454 µs) depende de lo que esté corriendo en ese instante: la pila Wi-Fi (prioridad 23, mayor que la nuestra), otras interrupciones o una lectura I2C en curso.
- **Límite:** la medición cubre la respuesta del software. No incluye el tiempo mecánico (el ventilador tarda en frenar y el servo unos 0,1 s en girar 60°). En el colector real, la parada de emergencia debería además cortar la energía por hardware.

## Prueba 2 – Lazo cerrado con servo (12-dic-2026)

Al calentar el BMP280 con los dedos sobre SP_on (ambiente + 1,50 °C), el sistema pasa a ENFRIANDO: verde parpadeando, LED amarillo encendido (orden de encender el ventilador) y servo a 90° (compuerta abierta). Al soltar el sensor y bajar a SP_off, vuelve a OPERANDO: amarillo apagado y servo a 0°. Con el botón presionado durante ENFRIANDO, pasa a EMERGENCIA: amarillo apagado, servo a 0° y rojo fijo. Al rearmar vuelve a OPERANDO y, si el sensor sigue caliente, la siguiente lectura lo lleva otra vez a ENFRIANDO.

> **Cambio del 16-dic:** este comportamiento era ambiguo (dentro de la banda de histéresis se quedaba en OPERANDO aunque estuviera enfriando). Desde el 16-dic, el rearme decide con la temperatura actual: T > SP_off → ENFRIANDO; si no, OPERANDO. Ver `docs/arquitectura.md`, "Salida de las paradas".

## Prueba 3 – Rearme con punto de decisión (16-dic-2026)

Firmware con el cambio del rearme (compilado el 16-dic con ESP-IDF v6.0.3). Calibración: ambiente 25,63 °C → SP_on = 27,13 °C y SP_off = 26,63 °C.

| T filtrada al rearmar | Rearmes | Destino | Resultado |
|---|---|---|---|
| Sobre SP_on: 28,31 · 28,69 · 29,23 · 29,35 · 29,39 · 29,47 °C | 6 | ENFRIANDO, sin pasar por OPERANDO | ✅ |
| Dentro de la banda (entre SP_off y SP_on): 26,69 · 26,70 · 26,75 · 26,97 °C | 4 | ENFRIANDO | ✅ Antes del cambio se quedaba en OPERANDO |
| Bajo SP_off: 26,46 °C | 1 | OPERANDO | ✅ |

**Otros resultados de la misma prueba**

- En cada salida de EMERGENCIA el monitor imprimió `retoma con T=… (SP_off=26.63 C)`.
- Enclavamiento: entre los 177 y 182 s se calentó el sensor estando en EMERGENCIA (de 26,36 a 28,69 °C filtrada) y el sistema no salió de EMERGENCIA hasta el rearme manual.
- Latencia botón → actuadores en estas 11 pulsaciones: 343 a 495 µs, mediana 432 µs. Juntando las 33 pulsaciones del 12 y del 16-dic: 197 a 495 µs, mediana 359 µs. El peor caso queda unas 100 veces por debajo de los 50 ms de NF1.
- En EMERGENCIA el sensor siguió midiendo cada 1 s, con los actuadores apagados.
- El celular conectado al panel se desconectó y volvió a conectarse al punto de acceso (consulta SA del Wi-Fi), sin efecto sobre el control.

## Conexiones en la protoboard (12-dic-2026)

Protoboard de 30 filas. La placa ocupa las filas 15–30: pines izquierdos en la columna B (filas 15–26) y derechos en la H (filas 15–30). Las filas 13 y 14 quedan tapadas por el borde de la placa. Resistencias de 220 Ω.

| Elemento | Pin (posición) | Conexiones |
|---|---|---|
| Riel + izquierdo (5 V) | VUSB (B24) | Cable A24 → riel + izquierdo |
| GND | GND (H27) | Cable J27 → riel − derecho; puente entre los dos rieles − en la fila 1 |
| Riel + derecho | — | No se usa |
| BMP280 | 3V3 (H29), GPIO21 (H15), GPIO22 (B16) | VCC → I29, SDA → I15, SCL → A16, GND → riel − |
| LED rojo | GPIO27 (B21) | A21 → A3; 220 Ω B3–B5; LED C5 (+) / C6 (−); A6 → riel − izquierdo |
| LED verde | GPIO17 (H16) | J16 → J2; 220 Ω H2–H4; LED G4 (+) / G5 (−); J5 → riel − derecho |
| Botón | GPIO16 (H17) | Patas en D9, D11, G9 y G11; J17 → J9; A11 → riel − izquierdo. Las filas 9 y 11 quedan ocupadas por el botón |
| Servo SG90 | GPIO18 (H19) | Señal (naranjo) → I19; rojo → riel + izquierdo (5 V); café → riel − |
| LED amarillo (indicador del ventilador) | GPIO19 (H18) | J18 → A10; 220 Ω B10–B12; LED A12 (+) / pata corta directo al riel − izquierdo |

**Transistor del ventilador (cuando llegue):** irá en la mitad derecha, filas 6, 7 y 8, que quedan libres para eso.
