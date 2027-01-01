# Hito 3 — Decisiones del equipo

Registro de las decisiones del hito 3: qué se eligió, qué otras opciones había y por qué. Sirve para que los dos integrantes puedan defender cualquier punto del diseño. La explicación técnica completa (tareas, sincronización, conexiones) está en `docs/hito3-arquitectura.md`.

## Resumen en una frase

El sistema mide el aire de la sala (BMP280) y el aire dentro del tubo (termocupla K con MAX6675); cuando el tubo queda 5 °C más caliente que la sala, una máquina de estados enciende un ventilador de 12 V a través de un relé, y lo apaga cuando la diferencia baja a 4,5 °C.

---

## 1. Lo que viene del hito 2 y se mantuvo

El hito 2 (EV2, nota 6,9) dejó una base que se reutilizó casi entera:

| Pieza | Quién la hizo | Qué hace | Cambió en el hito 3 |
|---|---|---|---|
| Migración de PlatformIO a ESP-IDF puro | Eduardo (nov) | Proyecto con `main/`, `sdkconfig.defaults` y particiones propias | No. Por eso ya no se usa PlatformIO |
| Máquina de estados `fsm.c` con pruebas SIL | Eduardo (12-dic) | 5 estados, eventos, salidas de Moore, histéresis | Solo se quitó el campo del servo |
| Tarea `control` con cola de eventos e ISR del botón | Eduardo (12-dic) | Productor–consumidor, botón al frente de la cola | Ahora recibe dos sensores |
| Punto de decisión del rearme, `retomar()` | Eduardo (16-dic) | Al salir de EMERGENCIA o FALLA, decide con la temperatura **actual** | No |
| Relé y LED amarillo en GPIO19 | Eduardo (23-dic) | El ventilador se maneja con relé; `VENTILADOR_NIVEL_ON` configurable | Cambia el módulo de relé |
| Panel web con `/api/temp` | Daniel y Eduardo | Gráfico, estado, CSV | Dos curvas y ΔT |

### La máquina de estados: igual que en el hito 2

Los mismos 5 estados (INICIO, OPERANDO, ENFRIANDO, EMERGENCIA, FALLA), las mismas transiciones y las mismas salidas. El único cambio de fondo es **qué número recibe**: antes, la temperatura del BMP280 comparada con "ambiente inicial + 1,5 °C"; ahora, la **diferencia** tubo − ambiente comparada con 5,0 / 4,5 °C. Como la FSM solo compara un número contra dos umbrales, no hubo que tocar su lógica.

La regla del rearme de Eduardo sigue igual:

- **EMERGENCIA** está enclavada: ninguna lectura ni falla la saca; solo el botón.
- Al rearmar (o cuando vuelve un sensor en FALLA), `retomar()` compara el delta **actual** con `sp_off` (4,50 °C): si está sobre, vuelve a ENFRIANDO; si no, a OPERANDO. Se compara con `sp_off` y no con `sp_on` para que, si el rearme cae dentro de la banda de histéresis, siga enfriando hasta llegar a 4,50 °C.
- Si se rearma antes de terminar la calibración (sin umbral todavía), vuelve a INICIO.

---

## 2. Decisiones nuevas del hito 3

### D1. Segundo sensor: termocupla K con MAX6675

| Opción | A favor | En contra |
|---|---|---|
| **Termocupla K + MAX6675** ✅ | Punta delgada que entra por un hoyo al tubo; aguanta mucha temperatura; salida digital por SPI (no usa el ADC) | Error típico de ±2 °C; resolución de 0,25 °C; tarda 0,22 s por medición |
| Otro BMP280 | Mismo driver | Misma dirección I2C (habría que cambiar un pin); no entra fácil al tubo |
| DS18B20 (1-Wire) | Más exacto (±0,5 °C) | No lo teníamos; otro protocolo más que aprender |
| Termistor NTC | Barato | Necesita ADC; el ADC2 no funciona con Wi-Fi activo |

**Por qué:** era el sensor disponible y el que mejor se mete en el tubo. Su error de ±2 °C se compensa con el offset (D3).

**Cómo se usa:** bus SPI2 de solo lectura (no tiene MOSI), reloj a 1 MHz (máximo del chip: 4,3 MHz), modo 0. Cada lectura trae 16 bits: la temperatura está en los bits 14 a 3, de a 0,25 °C, y el bit 2 avisa si la termocupla está desconectada.

### D2. Control por diferencia tubo − ambiente (5,0 / 4,5 °C)

| Opción | Problema |
|---|---|
| Temperatura absoluta del tubo (ej. 30 °C) | Depende del clima del día: en verano la sala ya puede estar a 30 °C |
| Ambiente inicial + 1,5 °C (hito 2) | Con un solo sensor no se distingue "la sala se calentó" de "el tubo se calentó" |
| **Diferencia tubo − ambiente** ✅ | Mide lo que importa en un colector: cuánto más caliente está el aire de adentro que el de afuera |

**Por qué 5 °C:** lo propuso Eduardo. Es fácil de lograr con un secador de pelo a distancia y deja margen sobre el error de los sensores.

### D3. Offset medido al arrancar

La termocupla y el BMP280 no marcan lo mismo en el mismo aire. En INICIO, con el tubo frío, se promedian **5 diferencias** tubo − ambiente y ese promedio se resta siempre.

- **Alternativa descartada:** un número fijo en el código. Cambia con cada termocupla y cada módulo.
- **Condición:** hay que **encender con el tubo frío**. Si se enciende tibio, el offset absorbe ese calor. Pasó en una prueba (offset +1,47 °C en vez de −0,52 °C).

### D4. Filtro: media móvil de 3 muestras por sensor

Suaviza saltos aislados (el MAX6675 salta de a 0,25 °C) sin retrasar mucho la respuesta: con una lectura por segundo, el filtro sigue al cambio en unos 2 s.

### D5. Histéresis de 0,5 °C

**Qué es:** dos umbrales en vez de uno. Enciende con delta ≥ 5,00 °C y apaga con delta ≤ 4,50 °C; entre los dos, se queda como estaba.

| Opción | Problema |
|---|---|
| Un solo umbral (5,00 °C para encender y apagar) | Con el ruido de las lecturas (pasos de 0,25 °C), el relé haría clic cada segundo cerca del límite (*chattering*): se gasta el contacto y el ventilador no alcanza a mover aire |
| Banda de 0,5 °C ✅ | Es el doble del paso del MAX6675 y mayor que el ruido del delta: para volver a cambiar hay que cruzar toda la banda |
| Banda más ancha (por ejemplo, 2 °C) | Apagaría demasiado tarde: el tubo quedaría mucho más frío de lo necesario |

**Cómo se hizo:** no es un filtro aparte. Cada estado de la FSM compara con su propio umbral: OPERANDO solo mira `sp_on` y ENFRIANDO solo mira `sp_off` (`sp_off = sp_on − 0,50`). El estado actual es la memoria que decide qué umbral se usa.

**Probado en la placa (29-dic):** entre 4,95 y 4,66 °C el sistema siguió enfriando, y se apagó recién en 4,49 °C. Gráfico en `docs/img/histeresis-hito3.png`.

### D6. Ventilador con relé (encendido/apagado), sin PWM

| Opción | A favor | En contra |
|---|---|---|
| **Relé** ✅ | Eduardo ya lo tenía probado; aísla los 12 V de la ESP32; muy simple | Solo enciende o apaga; es mecánico y se desgasta |
| MOSFET de nivel lógico (IRLZ44N) + PWM | Velocidad variable | Hay que comprar el MOSFET; el ventilador de 2 cables no informa su velocidad |
| PWM directo del GPIO | — | Imposible: un GPIO entrega pocos mA a 3,3 V y el ventilador pide 12 V |

**Por qué:** el control con histéresis solo necesita encender y apagar. La velocidad variable queda como mejora futura (MOSFET).

### D7. Módulo de relé de cada prototipo

| Prototipo | Módulo | Se activa con | `VENTILADOR_NIVEL_ON` en `board_pins.h` |
|---|---|---|---|
| Daniel | Escudo de relé para Wemos D1 mini (relé JQC-3FF-S-Z de 5 V, con transistor y diodo) | Nivel **alto** | `1U` (valor por defecto) |
| Eduardo | HL-52S | Nivel **bajo** | `0U` |

Del escudo D1 mini solo se usan 3 pines: 5V, GND y D1 (a GPIO19). El código escribe el nivel de "apagado" **antes** de configurar el pin, para que el relé no dé un pulso al arrancar.

### D8. Ventilador con fuente de 12 V y límite de corriente

En el hito 2 el ventilador de 12 V se usó a 5 V (giraba lento). Ahora usa la fuente de laboratorio a **12 V** con el límite en **0,3 A**: el ventilador consume unos 0,1 a 0,2 A, y el límite protege si hay un cortocircuito. Los 12 V solo pasan por los contactos del relé; nunca tocan la protoboard.

### D9. Se retiró el servo de la compuerta (29-dic)

| A favor de retirarlo | Lo que se pierde |
|---|---|
| El ventilador ya es el actuador del lazo: se enciende justo en ENFRIANDO | No se puede regular el paso de aire con la compuerta |
| Menos corriente desde el USB: el servo zumbaba y podía reiniciar la placa (*brown-out*) | |
| Un punto de falla menos y GPIO18 libre | |
| Código más simple: se eliminó el PWM del LEDC y el ángulo en la FSM | |

**Qué cambió en el código:** se quitó `servo_grados` de `fsm_salidas_t`, de `actuadores.c`, de `control.c` y de la pantalla. La pantalla ahora dice `VENTILADOR ON/OFF`. Las pruebas de la FSM pasaron de 45 a 40 (se quitaron las 5 que revisaban el ángulo del servo en cada estado). El componente `esp_driver_ledc` ya no se usa.

### D10. Tarea propia para la termocupla

**Alternativa:** leer los dos sensores en la tarea `temperature`.

**Por qué separadas:** usan buses distintos (I2C y SPI), y así cada una lleva su propio ritmo y una falla de un sensor no retrasa al otro. Las dos tienen prioridad 5 porque son igual de importantes. La tarea `control` sigue siendo la más alta (6).

### D11. La pantalla la dibuja la tarea dueña del I2C

**Alternativa:** una tarea propia para la pantalla. Como la OLED comparte el bus I2C con el BMP280, dos tareas en el mismo bus obligan a protegerlo con otro mutex.

**Por qué así:** la tarea `temperature` ya era la única dueña del bus. Lee el BMP280 y **después** dibuja la pantalla, una cosa tras otra. Para dibujar copia los datos del tubo (mutex `s_lock`) y del control (sección crítica), suelta todo y recién ahí envía la imagen. La imagen (1 KB) es `static`, fuera de la pila de la tarea, y la pila de la tarea subió de 4096 a 6144 bytes por el formateo de texto.

**Si la pantalla falla:** se reintenta cada 5 s y el control sigue funcionando.

### D12. Vigilancia de los dos sensores

Si **cualquiera** de los dos pasa más de 3 s sin entregar datos, la FSM pasa a FALLA y apaga el ventilador. Sin uno de los dos no hay diferencia que calcular, así que no se puede controlar.

### D13. Pantalla: qué mostrar

Barra con el estado, el tubo en grande (es lo que se calienta), el ambiente, el delta con el umbral (`>5.0`) y una última línea que dice qué hacer: `VENTILADOR ON/OFF`, `BOTON = REARMAR` o `REVISAR SENSORES`. El dibujo (`pantalla.c`, `oled_gfx.c`) es C puro y se prueba en el PC.

### D14. Adaptador impreso en 3D entre el ventilador y el tubo

Placa de 40 × 40 mm con 4 agujeros a 32 mm (se atornilla al ventilador con M3 autorroscantes) y un encaje por fuera para PVC de 40 mm, con 0,4 mm de holgura. Se imprime en **PETG** porque el PLA se ablanda cerca de 55 °C y el tubo recibe aire caliente.

### D15. Montaje por fases

Se armó de lo más simple a lo más delicado (LEDs → BMP280 → termocupla → pantalla → relé → ventilador → tubo), probando cada fase antes de seguir. Así cada problema apareció solo y se pudo aislar: un cable de I2C en TX/RX, un monitor abierto dos veces, el servo sin alimentación suficiente.

### D16. Entorno de desarrollo

ESP-IDF **v6.0.3** instalado en WSL (Ubuntu), igual que la versión de referencia del proyecto. La placa se pasa a WSL con `usbipd`. PlatformIO ya no se usa desde la migración de Eduardo; la carpeta `.platformio` en WSL es una instalación antigua y no afecta.

---

## 3. Mejoras pendientes (si queda tiempo)

| Mejora | Por qué |
|---|---|
| Fase 7: montar en el tubo y medir con el secador | Es la prueba real del prototipo (EV4) |
| El servidor web arma el JSON con el mutex tomado | Sería más limpio copiar `s_data`, soltar el mutex y armar el texto después, como ya se hace con `s_info` |
| MOSFET para velocidad variable | Permitiría un control proporcional en vez de encendido/apagado |
| Guardar el offset en la memoria NVS | Evitaría depender de encender con el tubo frío |
| Medir la exactitud contra un termómetro de referencia | La termocupla tiene ±2 °C; el offset corrige la diferencia entre sensores, no el error absoluto |
