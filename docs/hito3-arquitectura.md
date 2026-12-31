# Hito 3 — Arquitectura, conexiones y sincronización (Grupo 5)

Prototipo a escala del colector SBS. La ESP32 mide dos temperaturas: el **aire de la sala** (BMP280) y el **aire dentro del tubo de PVC** (termocupla K con MAX6675). Cuando el tubo queda **5 °C más caliente** que la sala, enciende el ventilador de 12 V a través de un relé, y lo apaga cuando la diferencia baja a **4,5 °C** (histéresis). Un botón de emergencia por interrupción detiene todo. Tres LEDs, una pantalla OLED y un panel web muestran el estado.

Cambios respecto del hito 2:

| Hito 2 | Hito 3 |
|---|---|
| Un sensor (BMP280) | Dos sensores: BMP280 (ambiente) y MAX6675 con termocupla K (tubo) |
| Control por temperatura absoluta (ambiente + 1,5 °C) | Control por **diferencia** tubo − ambiente (5,0 / 4,5 °C) |
| Ventilador y compuerta (servo SG90) | **Solo ventilador**: el servo se retiró (ver `docs/hito3-decisiones.md`) |
| Ventilador de 12 V a 5 V | Ventilador de 12 V con su fuente de 12 V |
| Relé HL-52S (activo en bajo) | Escudo de relé para Wemos D1 mini (activo en alto) |
| Sin pantalla | Pantalla OLED 128×64 (SSD1306) |
| Dos tareas propias | Tres tareas propias: `control`, `temperature`, `termocupla` |

> Los diagramas principales están como imagen en `docs/img/` (PNG para las diapositivas y SVG para editar). También van en Mermaid, que GitHub dibuja solo.

---

## 1. Diagrama de bloques (hardware)

![Hardware y buses del hito 3](img/hardware-hito3.png)

Versión en Mermaid:

```mermaid
flowchart LR
    subgraph IN[Entradas]
        BMP[BMP280<br/>aire de la sala<br/>I2C 0x76]
        TC[Termocupla K + MAX6675<br/>aire del tubo<br/>SPI]
        BTN[Botón de emergencia<br/>GPIO16 + pull-up]
    end
    subgraph MCU[ESP32 DevKit · FreeRTOS · ESP-IDF 6.0.3]
        I2C[Periférico I2C<br/>GPIO21 / 22]
        SPI[Periférico SPI2<br/>GPIO14 / 25 / 26]
        GPIOI[GPIO + interrupción<br/>flanco de bajada]
        GPIOO[GPIO salida]
        WIFI[Wi-Fi AP + HTTP]
    end
    subgraph OUT[Salidas]
        OLED[Pantalla OLED<br/>I2C 0x3C]
        LV[LED verde · GPIO17]
        LR[LED rojo · GPIO27]
        LA[LED amarillo · GPIO19]
        REL[Relé 5 V<br/>escudo D1 mini] --> FAN[Ventilador 12 V]
        PSU[Fuente 12 V<br/>límite 0,3 A] --> REL
        WEB[Panel web<br/>celular / PC]
    end
    BMP --> I2C
    I2C --> OLED
    TC --> SPI
    BTN --> GPIOI
    GPIOO --> LV
    GPIOO --> LR
    GPIOO -->|GPIO19 · activo en alto| REL
    GPIOO -->|GPIO19| LA
    WIFI --> WEB
```

---

## 2. Conexiones

Placa: ESP32 DevKit de 38 pines con USB-C (chip USB CP2102). En la placa los pines dicen "G" y el número: GPIO14 es `G14`. Todos los números de pin están en `main/board_pins.h`.

### Rieles de la protoboard

| Riel | Viene de | Alimenta |
|---|---|---|
| 3,3 V | Pin **3V3** de la ESP32 | BMP280, MAX6675, OLED |
| 5 V | Pin **5V** (o VIN) de la ESP32, que viene del USB | Relé |
| GND | Pin **GND** de la ESP32 | Todo: LEDs, botón, sensores, OLED, relé |

### Tabla de pines

| Componente | Pin del componente | Pin de la ESP32 | Nota |
|---|---|---|---|
| LED verde | ánodo (pata larga) | G17, con 220 Ω en serie | cátodo a GND |
| LED rojo | ánodo | G27, con 220 Ω | cátodo a GND |
| LED amarillo | ánodo | G19, con 220 Ω | cátodo a GND; se prende junto con el relé |
| Botón | una pata | G16 | la pata **en diagonal** a GND; sin resistencia (pull-up interno) |
| BMP280 | VCC / GND | 3V3 / GND | **nunca a 5 V** |
| BMP280 | SDA / SCL | G21 / G22 | dirección I2C 0x76 |
| OLED GME12864-11 | VCC / GND | 3V3 / GND | **leer el orden impreso**: algunas traen GND primero |
| OLED GME12864-11 | SDA / SCL | G21 / G22 | mismo bus que el BMP280, dirección 0x3C |
| MAX6675 | VCC / GND | 3V3 / GND | |
| MAX6675 | SCK / CS / SO | G14 / G25 / G26 | termocupla K en los tornillos + y − |
| Relé (escudo D1 mini) | 5V / GND | riel 5 V / GND | los otros 13 pines del escudo quedan sin conectar |
| Relé (escudo D1 mini) | D1 | G19 | señal: en alto, el relé se cierra |
| Relé | COM | (+) de la fuente de 12 V | tornillo del medio |
| Relé | NO | rojo del ventilador | NC queda libre |
| Ventilador | negro | (−) de la fuente de 12 V | |
| — | — | G18 | **libre** (era el servo en el hito 2) |

**Los 12 V nunca tocan la protoboard ni la ESP32.** Solo pasan por los tornillos del relé y los cables del ventilador. El relé aísla los dos circuitos: su bobina es de 5 V (lado ESP32) y sus contactos manejan los 12 V (lado ventilador).

### Por qué estos pines

- **No se usan GPIO 0, 2, 5, 12 y 15**: son pines de arranque (*strapping*). Su nivel al encender decide el modo de booteo.
- **No se usan GPIO 1 y 3 (TX y RX)**: son el puerto serie del monitor. En esta placa están **entre G22 y G21**; si un cable de I2C cae ahí, el monitor muestra caracteres raros.
- **GPIO 25 y 26 sirven para la termocupla** aunque son del ADC2 (que no funciona con Wi-Fi activo), porque aquí se usan como digitales, no como analógicos.
- **GPIO 34 a 39 quedan libres para entradas analógicas futuras**: son solo entrada y no tienen pull-up.

### Fuente de 12 V

Fuente de laboratorio NEWRUIKE XCRK305MS (0–30 V, 0–5 A). Se ajusta a **12 V** y se limita la corriente a **0,3 A** *antes* de conectar el ventilador. El ventilador de 40 mm consume unos 0,1 a 0,2 A, así que el límite no lo frena, pero protege si hay un cortocircuito.

---

### Tipo de cada componente y por qué bus llega

Para la ESP32 **todas las señales son digitales**. La única analógica es la termocupla, y el MAX6675 la convierte a digital antes de que llegue a la placa. No se usa el ADC interno de la ESP32: el ADC2 deja de funcionar con el Wi-Fi activo y el ADC1 es poco lineal.

| Componente | Qué es | Señal | Bus / interfaz | Detalle |
|---|---|---|---|---|
| ESP32 DevKit | Microcontrolador de 2 núcleos con Wi-Fi | — | — | Corre FreeRTOS a 160 MHz |
| BMP280 | Sensor de temperatura (y presión) del aire de la sala | **Digital**: mide en analógico por dentro y entrega el número ya convertido | I2C, dirección 0x76 | Resolución 0,01 °C |
| Termocupla K | Dos metales unidos en la punta: generan unos 41 µV por °C | **Analógica** | — (va al MAX6675) | Mide el aire dentro del tubo |
| MAX6675 | Conversor de termocupla a digital: amplifica, compensa la junta fría y convierte | **Digital** (12 bits) | SPI, solo lectura | Pasos de 0,25 °C; 0,22 s por medición |
| Pantalla OLED | Visualizador de 128 × 64 píxeles, controlador SSD1306 | **Digital** | I2C, dirección 0x3C | Mismo bus que el BMP280 |
| Botón | Entrada mecánica | **Digital** (0 o 1) | GPIO con interrupción | Pull-up interno; flanco de bajada |
| LEDs | Indicadores | **Digital** (encendido/apagado) | GPIO de salida | 220 Ω en serie |
| Relé (escudo D1 mini) | Interruptor electromecánico con transistor y diodo | **Digital** (encendido/apagado) | GPIO de salida | Bobina de 5 V; contactos para los 12 V |
| Ventilador de 12 V | Actuador del lazo | Potencia (encendido/apagado) | Contactos del relé | Fuente aparte, límite 0,3 A |

### Los buses y cuáles se comparten

| Bus | Pines | Quién lo usa | ¿Compartido? | Cómo se reparte |
|---|---|---|---|---|
| **I2C** | G21 (SDA), G22 (SCL) | BMP280 (0x76) y OLED (0x3C) | **Sí, en el cable**: dos aparatos en los mismos 2 hilos | Cada aparato tiene su **dirección**: la ESP32 nombra al que quiere y solo ese responde. En el software tiene **un solo dueño**, la tarea `temperature`, que usa uno y después el otro |
| **SPI2** | G14 (SCK), G25 (CS), G26 (SO) | MAX6675 | No | Dueña única: la tarea `termocupla`. El cable CS elige al MAX6675 |
| **GPIO** | G16 (entrada); G17, G27, G19 (salidas) | Botón; LEDs y relé | No | El botón lo atiende la ISR; las salidas solo las escribe `control`. G19 maneja a la vez el relé y el LED amarillo |
| **UART0** | TX (G1), RX (G3), por el USB | Monitor serie y carga del programa | No | Lo usa ESP-IDF; no se conecta nada más ahí |
| **Wi-Fi** | Antena interna | Panel web (`/api/temp`) | — | Lo atiende la tarea HTTP de ESP-IDF |

**Diferencia entre I2C y SPI:** I2C usa 2 cables para todos y separa a los aparatos por dirección; es más lento (aquí 100 kHz para el BMP280 y 400 kHz para la pantalla) pero ahorra pines. SPI usa un cable de selección (CS) por aparato y un reloj más rápido; aquí basta 1 MHz porque el MAX6675 entrega solo 16 bits por lectura.

## 3. Arquitectura de software por capas

| Capa | Archivos | Responsabilidad |
|---|---|---|
| Aplicación | `fsm.c`, `control.c`, `pantalla.c`, `main.c` (web) | Qué hacer: estados, transiciones, umbrales, qué mostrar |
| Sistema operativo | FreeRTOS: tareas, cola, mutex, sección crítica, ISR | Cuándo y en qué orden: planificación por prioridades |
| Drivers | `bmp280.c`, `max6675.c`, `oled.c`, `oled_gfx.c`, `actuadores.c`, drivers de ESP-IDF (I2C, SPI, GPIO) | Cómo hablar con el hardware |
| Hardware | ESP32, BMP280, MAX6675, OLED, LEDs, relé, ventilador | — |

`fsm.c`, `pantalla.c`, `oled_gfx.c` y `max6675_decode.h` son **C puro**: no incluyen nada de ESP-IDF. Por eso se compilan y prueban en el PC (pruebas SIL) y el mismo código corre en la placa (pruebas HIL).

---

## 4. Tareas, eventos e interrupción

### Diagrama de tareas y sincronización

![Tareas, eventos y sincronización](img/diagrama-sincronizacion-hito3.png)

Versión en Mermaid (la misma información):

```mermaid
flowchart TB
    subgraph PROD[Productores de eventos]
        direction LR
        ISR([ISR del botón<br/>GPIO16])
        TS[Tarea temperature<br/>prioridad 5 · cada 1 s<br/>BMP280 + pantalla OLED]
        TT[Tarea termocupla<br/>prioridad 5 · cada 1 s<br/>MAX6675]
    end
    COLA[(Cola s_cola<br/>8 mensajes)]
    TC[Tarea control · prioridad 6<br/>offset + filtro + delta + FSM]
    ACT[LEDs · relé del ventilador]
    subgraph COMP[Datos compartidos]
        direction LR
        SDATA[(s_data · lecturas<br/>MUTEX s_lock)]
        SINFO[(s_info · estado y delta<br/>SECCIÓN CRÍTICA s_mux)]
    end
    HTTP[Tarea HTTP de ESP-IDF<br/>prioridad 5 · /api/temp]
    ISR -->|EV_BOTON al frente| COLA
    TS -->|EV_TEMP ambiente| COLA
    TT -->|EV_TEMP tubo| COLA
    COLA -->|xQueueReceive| TC
    TC -->|dueño único| ACT
    TC -->|escribe| SINFO
    TS -->|escribe| SDATA
    TT -->|escribe| SDATA
    SDATA -->|lee| HTTP
    SINFO -->|lee| HTTP
    SDATA -.->|lee tubo para la pantalla| TS
    SINFO -.->|lee estado para la pantalla| TS
```

Las flechas punteadas son la pantalla: la tarea `temperature` lee la termocupla (de `s_data`) y el estado del control (de `s_info`) para dibujar la OLED.

### Tabla de tareas

En FreeRTOS, **un número más alto significa más prioridad**. La prioridad 0 es la más baja (tarea *idle*). Una interrupción (ISR) corta a cualquier tarea, tenga la prioridad que tenga.

| Elemento | Prioridad | Cómo se activa | Qué hace | Es dueño de |
|---|---|---|---|---|
| ISR del botón | hardware (sobre todas las tareas) | Flanco de bajada en GPIO16 | Anota la hora y pone `EV_BOTON` **al frente** de la cola. Nada más | — |
| `control` | **6** (la más alta de las nuestras) | Bloqueada en `xQueueReceive` hasta que llega un evento, o cada 250 ms | Antirrebote, calibración del offset, filtro, delta, FSM, salidas | FSM, LEDs y relé |
| `temperature` | 5 | Periódica: `xTaskDelayUntil` cada 1 s | Lee el BMP280, envía `EV_TEMP` (ambiente) y dibuja la OLED | Bus I2C (BMP280 y OLED) |
| `termocupla` | 5 | Periódica: `xTaskDelayUntil` cada 1 s | Lee el MAX6675 y envía `EV_TEMP` (tubo) | Bus SPI (MAX6675) |
| HTTP (ESP-IDF) | 5 | Cuando llega una petición del navegador | Responde `/api/temp` con las lecturas y el estado | — |
| Wi-Fi (ESP-IDF) | 23 | Interna del SDK | Pila de red | Radio |

### Por qué estas prioridades

- **`control` (6) está sobre las tareas de sensores (5) por criticidad.** Una emergencia no puede esperar a que termine una lectura I2C o SPI. Como `control` pasa casi todo el tiempo **bloqueada** esperando la cola, no le quita CPU a nadie: solo despierta cuando hay algo que decidir.
- **`temperature` y `termocupla` tienen la misma prioridad (5)** porque son igual de importantes y ninguna depende de la otra. Si las dos quedan listas al mismo tiempo, FreeRTOS las alterna (*round-robin*). En la práctica casi nunca coinciden: pasan el 99 % del tiempo dormidas en `xTaskDelayUntil`.
- **El botón entra al frente de la cola** (`xQueueSendToFrontFromISR`): si hay lecturas esperando, la emergencia se procesa primero.
- **La latencia real se mide** y se imprime en el monitor: `latencia boton -> actuadores = ... us`. En las pruebas del hito 3 dio entre **318 y 738 µs** (menos de 1 ms).

### Los eventos

Son los mensajes que viajan por la cola hacia la tarea `control`:

| Evento | Quién lo envía | Cuándo | Qué datos lleva |
|---|---|---|---|
| `EV_TEMP` (fuente AMBIENTE) | Tarea `temperature` | Cada 1 s, si el BMP280 respondió | Temperatura en centésimas (2286 = 22,86 °C) y hora |
| `EV_TEMP` (fuente TUBO) | Tarea `termocupla` | Cada 1 s, si el MAX6675 respondió | Temperatura en centésimas y hora |
| `EV_BOTON` | ISR del botón | Al presionar el botón | Solo la hora (para el antirrebote y la latencia) |

Y dos eventos que **genera la propia tarea `control`** y pasa directo a la FSM (no viajan por la cola):

| Evento | Cuándo |
|---|---|
| `EV_LISTO` | Terminó la calibración: juntó 5 pares tubo/ambiente y calculó el offset |
| `EV_SIN_SENSOR` | Pasaron más de 3 s sin lecturas de **cualquiera** de los dos sensores |

### Un ciclo completo, paso a paso

```mermaid
sequenceDiagram
    participant TT as termocupla (5)
    participant TS as temperature (5)
    participant Q as Cola s_cola
    participant C as control (6)
    participant R as Relé / LEDs
    TS->>TS: lee BMP280 (I2C)
    TS->>Q: EV_TEMP ambiente
    Q-->>C: despierta (tiene más prioridad)
    C->>C: filtra ambiente (media de 3)
    TS->>TS: dibuja la OLED y duerme hasta el próximo segundo
    TT->>TT: lee MAX6675 (SPI)
    TT->>Q: EV_TEMP tubo
    Q-->>C: despierta
    C->>C: filtra tubo, delta = tubo − ambiente − offset
    C->>C: fsm_paso(EV_TEMP, delta)
    C->>R: aplica salidas del estado
    C->>C: publica estado en s_info (sección crítica)
    C->>Q: vuelve a esperar
```

---

## 5. Sincronización y recursos compartidos

La primera decisión fue **minimizar lo compartido**: cada recurso tiene un **dueño único**, y si una sola tarea lo toca no puede haber una carrera ni hace falta protección. Solo donde dos tareas comparten un dato se usa una primitiva del RTOS, la más simple que sirve en cada caso.

### Recursos NO compartidos (dueño único)

| Recurso | Único dueño | Por qué no necesita protección |
|---|---|---|
| Bus I2C: BMP280 **y** OLED | `temperature` | La misma tarea lee el sensor y después dibuja la pantalla, una cosa tras otra. Nunca hay dos transacciones a la vez |
| Bus SPI: MAX6675 | `termocupla` | Nadie más usa el SPI |
| LEDs y relé (GPIO 17, 27, 19) | `control` | Solo `control` llama a `actuadores.c` |
| Estado de la FSM, offset, filtros, contador de calibración | `control` | Son variables locales de la tarea |
| Imagen de la pantalla (`fb`, 1 KB) | `temperature` | Variable `static` que solo usa esa tarea |

### Recursos compartidos (necesitan protección)

| Recurso | Escriben | Leen | Mecanismo | Archivo |
|---|---|---|---|---|
| Eventos (`s_cola`) | `temperature`, `termocupla` y la ISR | `control` | **Cola** de FreeRTOS, 8 mensajes | `control.c` |
| Lecturas (`s_data`: ambiente y tubo, con su hora y errores) | `temperature` y `termocupla` | HTTP, y `temperature` para la pantalla | **Mutex** `s_lock` | `main.c` |
| Estado del control (`s_info`: estado, umbrales, offset, delta) | `control` | HTTP, y `temperature` para la pantalla | **Sección crítica** `s_mux` | `control.c` |

### Por qué cada mecanismo

- **Cola** entre sensores y control: hay **tres productores** (dos tareas y una ISR) y **un consumidor**. La cola de FreeRTOS ya viene protegida por dentro, guarda el orden de llegada y despierta a `control` en cuanto llega algo, sin que tenga que estar preguntando. Además se puede usar desde una ISR con la versión `FromISR`, que nunca bloquea.
- **Mutex** para `s_data`: varias tareas escriben y leen una estructura de muchos campos. Sin protección, la web podría leer la mitad de una lectura nueva y la otra mitad de una vieja. El mutex permite operaciones algo largas (armar el JSON), y el mutex de FreeRTOS tiene **herencia de prioridad**, lo que evita la inversión de prioridades. Si no se consigue en 100 ms, la web responde `503` en vez de quedarse colgada.
- **Sección crítica** para `s_info`: son 5 asignaciones, unos pocos microsegundos. En la ESP32 de dos núcleos, `taskENTER_CRITICAL` es un *spinlock*: más liviano que un mutex y **nunca deja bloqueada a `control`**, que es la tarea más importante. Los lectores sacan una **copia** completa con `control_info()` y después trabajan con la copia, sin nada tomado.

### Por qué la pantalla no necesitó un mutex nuevo

El BMP280 y la OLED comparten el bus I2C. Si los manejaran dos tareas distintas, habría que proteger el bus. Se decidió que **la misma tarea `temperature` haga las dos cosas**, en orden: lee el sensor y después dibuja. Así el bus sigue con un dueño único. Para dibujar, la tarea copia la temperatura del tubo (con el mutex, rápido) y el estado del control (con la sección crítica, rápido), suelta todo y recién ahí dibuja y envía la imagen (unos 25 ms a 400 kHz).

### Qué pasa si falta un sensor

- La tarea del sensor no se bloquea: sigue reintentando cada segundo y deja el error en `s_data`.
- La tarea `control` revisa en cada despertar (como mínimo cada 250 ms) cuándo llegó la última lectura de **cada** sensor. Si alguno pasa más de 3 s sin datos, envía `EV_SIN_SENSOR` a la FSM, que pasa a **FALLA** y apaga el ventilador.
- Si la termocupla se suelta, el MAX6675 lo detecta (bit D2) y la pantalla muestra `TC ABIERTA`.
- Si la pantalla no responde, se reintenta cada 5 s y el resto del sistema sigue igual.

---

## 6. Cómo se decide enfriar: los dos sensores

### El cálculo

```
delta = T_tubo (filtrada) − T_ambiente (filtrada) − offset
```

1. **Filtro:** cada sensor pasa por una **media móvil de 3 muestras**. Suaviza saltos aislados (el MAX6675 mide de a 0,25 °C y a veces salta).
2. **Offset:** en INICIO, con el tubo a temperatura ambiente, se juntan **5 pares** tubo/ambiente y se promedia la diferencia. Corrige que los dos sensores no marcan exactamente lo mismo (la termocupla tiene un error típico de ±2 °C). En las pruebas salió entre −0,52 y +0,09 °C cuando se arrancó en frío.
3. **Delta:** se calcula cada vez que llega una lectura del tubo, si la del ambiente es reciente (menos de 3 s).

Por eso hay que **encender siempre con el tubo frío**: si se enciende tibio, el offset absorbe ese calor y el umbral queda corrido. En una prueba se encendió con la termocupla tibia y el offset salió +1,47 °C: hubo que calentar 1,5 °C más para que enfriara.

### Histéresis: qué es y cómo se hizo

**Qué es.** Histéresis significa usar **dos umbrales distintos**: uno para encender y otro, más bajo, para apagar. Es lo mismo que hace el termostato de una estufa o de un refrigerador: no se prende y se apaga en el mismo grado exacto.

**El problema que resuelve.** Con un solo umbral (por ejemplo, 5,00 °C para todo), cuando el delta oscila cerca del límite pasaría esto, segundo a segundo: 5,02 → enciende · 4,98 → apaga · 5,01 → enciende · 4,99 → apaga. El relé haría clic cada segundo (se gasta, porque es mecánico) y el ventilador nunca alcanzaría a mover aire. A ese parpadeo se le llama *chattering*. Las lecturas siempre tienen algo de ruido (el MAX6675 salta de a 0,25 °C), así que esto pasaría seguro.

**La regla del proyecto:**

| Si está en... | Pasa a... | Cuando... |
|---|---|---|
| OPERANDO (ventilador apagado) | ENFRIANDO | delta **≥ 5,00 °C** (`sp_on`) |
| ENFRIANDO (ventilador encendido) | OPERANDO | delta **≤ 4,50 °C** (`sp_off`) |
| Cualquiera de los dos | **se queda donde está** | delta entre 4,50 y 5,00 °C (la banda) |

Para volver a cambiar hay que cruzar toda la banda de 0,5 °C, y el ruido de las lecturas es menor que eso. Por eso deja de tiritar.

![Histéresis: la regla y la prueba real](img/histeresis-hito3.png)

**Cómo se programó.** La histéresis no es un filtro aparte: sale sola de la máquina de estados, porque **cada estado compara con un umbral distinto**. En `control.c` se fijan los dos números:

```c
#define DELTA_ON_CENTI    500   /* enfría con 5,00 °C          */
#define HISTERESIS_CENTI  50    /* para 0,50 °C más abajo       */
lim.sp_on  = DELTA_ON_CENTI;                      /* 500 → 5,00 °C */
lim.sp_off = DELTA_ON_CENTI - HISTERESIS_CENTI;   /* 450 → 4,50 °C */
```

Y en `fsm.c`, cada estado mira solo el umbral que le corresponde:

```c
case FSM_OPERANDO:   /* ventilador apagado: solo mira sp_on  */
    if (ev == EV_TEMP && delta >= lim->sp_on)  return FSM_ENFRIANDO;
    return FSM_OPERANDO;
case FSM_ENFRIANDO:  /* ventilador encendido: solo mira sp_off */
    if (ev == EV_TEMP && delta <= lim->sp_off) return FSM_OPERANDO;
    return FSM_ENFRIANDO;
```

Un delta de 4,80 °C deja a OPERANDO en OPERANDO (no llega a 5,00) y a ENFRIANDO en ENFRIANDO (no baja de 4,50). El estado actual es la "memoria" que decide cuál de los dos umbrales se usa.

**Evidencia real (29-dic, monitor serie):** a los 30 s el delta llegó a 5,65 °C y pasó a ENFRIANDO. Mientras se enfriaba, el delta bajó a 4,95, 4,87, 4,74 y 4,66 °C, y **siguió en ENFRIANDO** porque todavía estaba sobre 4,50. Recién a los 222 s, con 4,49 °C, volvió a OPERANDO. El relé hizo un solo clic al encender y uno al apagar.

**Por qué 0,5 °C de banda.** Es el doble del paso del MAX6675 (0,25 °C) y mayor que el ruido observado del delta (unas décimas). Una banda más ancha haría el control más lento en apagar; una más angosta volvería a tiritar.

---

## 7. La máquina de estados

Es la misma del hito 2 (Moore: las salidas dependen solo del estado). Lo único que cambió es **qué valor recibe**: ahora la FSM recibe el delta en vez de la temperatura absoluta, y los umbrales son de delta. Por eso `fsm.c` casi no se tocó y sus pruebas siguen sirviendo.

![Máquina de estados](img/maquina-estados-hito3.png)

Versión en Mermaid:

```mermaid
stateDiagram-v2
    state RETOMAR <<choice>>
    [*] --> INICIO
    INICIO --> OPERANDO: EV_LISTO (offset calculado)
    INICIO --> EMERGENCIA: botón
    INICIO --> FALLA: sin sensor > 3 s
    OPERANDO --> ENFRIANDO: delta ≥ 5,00 °C
    ENFRIANDO --> OPERANDO: delta ≤ 4,50 °C
    OPERANDO --> EMERGENCIA: botón
    ENFRIANDO --> EMERGENCIA: botón
    OPERANDO --> FALLA: sin sensor > 3 s
    ENFRIANDO --> FALLA: sin sensor > 3 s
    FALLA --> EMERGENCIA: botón
    EMERGENCIA --> RETOMAR: botón (rearme)
    FALLA --> RETOMAR: vuelve la lectura
    RETOMAR --> ENFRIANDO: delta > 4,50 °C
    RETOMAR --> OPERANDO: delta ≤ 4,50 °C
```

`RETOMAR` no es un estado: es un **punto de decisión** (la función `retomar()` que agregó Eduardo). Al salir de EMERGENCIA o FALLA, decide adónde volver con el delta **actual**, no con lo que hacía antes de la parada. Si se rearma antes de terminar la calibración (todavía sin umbral), vuelve a INICIO.

| Estado | LED verde | LED rojo | Ventilador (y LED amarillo) | Pantalla, última línea |
|---|---|---|---|---|
| INICIO | fijo | fijo (prueba de lámpara) | apagado | `VENTILADOR OFF` (barra: `CALIBRANDO`) |
| OPERANDO | fijo | apagado | apagado | `VENTILADOR OFF` |
| ENFRIANDO | parpadea | apagado | **encendido** | `VENTILADOR ON` |
| EMERGENCIA | apagado | fijo | apagado | `BOTON = REARMAR` |
| FALLA | apagado | parpadea | apagado | `REVISAR SENSORES` |

---

## 8. Qué muestra la pantalla OLED

```
┌────────────────────────────┐
│ OPERANDO                G5 │  ← barra invertida: estado de la FSM (CALIBRANDO durante INICIO)
│ TUBO   32.4°C              │  ← última lectura de la termocupla, en grande
│ AMB    27.5°C              │  ← última lectura del BMP280
│ DT     +3.5°C         >5.0 │  ← delta que usa el control, y el umbral para enfriar
│ VENTILADOR OFF             │  ← actuador, o qué hacer para salir del estado
└────────────────────────────┘
```

| Elemento | Significado |
|---|---|
| Barra superior | Estado de la máquina. Durante INICIO dice `CALIBRANDO` mientras mide el offset |
| `G5` | Grupo 5 |
| `TUBO` | Temperatura del aire dentro del tubo (termocupla). `--.-` si no hay lectura |
| `AMB` | Temperatura de la sala (BMP280). `SIN DATO` si no hay lectura |
| `DT` | Delta: tubo − ambiente − offset, ya filtrado. Es **el número que decide** |
| `>5.0` | Umbral de enfriamiento (`sp_on`). Cuando DT llega a este valor, enfría |
| Última línea | `VENTILADOR ON/OFF`; en EMERGENCIA `BOTON = REARMAR`; en FALLA `REVISAR SENSORES`; si se suelta la termocupla, `DT` muestra `TC ABIERTA` |

**Por qué DT no es exactamente TUBO − AMB:** TUBO y AMB son la **última lectura cruda** de cada sensor, mientras que DT usa las lecturas **filtradas** (media de 3) y le resta el offset. La diferencia es de unas décimas.

La pantalla se actualiza una vez por segundo, cuando la tarea `temperature` termina de leer el BMP280.

---

## 9. Pruebas

| Prueba | Tipo | Resultado |
|---|---|---|
| `tests/fsm_host.c` (máquina de estados) | SIL, en el PC | 40/40 |
| `tests/max6675_host.c` (decodificación de la termocupla) | SIL | 10/10 |
| `tests/oled_host.c` (formato y dibujo de la pantalla) | SIL | 13/13 |
| `tests/logic.cjs` (panel web) | SIL | PASS |
| Montaje por fases en la placa | HIL | Fases 1 a 6 OK; la 7 (montaje en el tubo) pendiente. Ver `docs/hito3-montaje.md` |

```bash
gcc -Imain tests/fsm_host.c main/fsm.c -o fsm && ./fsm
gcc -Imain tests/max6675_host.c -o max && ./max
gcc -Imain tests/oled_host.c main/pantalla.c main/oled_gfx.c main/fsm.c -o oled && ./oled
node tests/logic.cjs
```

Las pruebas de la FSM bajaron de 45 a 40 porque se quitaron las 5 que revisaban el ángulo del servo en cada estado.

### Mediciones en la placa (29-dic-2026)

| Medición | Valor |
|---|---|
| Latencia botón → actuadores | 318 – 738 µs |
| Offset medido en frío | −0,52 °C y +0,09 °C (dos arranques) |
| Entrada a ENFRIANDO | delta 5,05 – 5,65 °C (la lectura llega cada 1 s, por eso puede pasar un poco de 5,00) |
| Salida de ENFRIANDO | delta 4,49 °C |
| Memoria libre (heap) | ~200 KB, estable durante toda la prueba |
