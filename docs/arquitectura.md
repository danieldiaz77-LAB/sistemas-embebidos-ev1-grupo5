# Arquitectura EV2 — Lazo cerrado de temperatura (Grupo 5)

Prototipo a escala del colector SBS: la ESP32 mide la temperatura del aire (BMP280), decide con una máquina de estados y actúa sobre un ventilador y una compuerta (servo). Un botón de emergencia por interrupción detiene los actuadores. Los LEDs muestran el estado.

> Los diagramas están en Mermaid: GitHub los dibuja solo. Para las diapositivas, pegar cada bloque en https://mermaid.live y exportar a PNG/SVG.

---

## 1. Diagrama de bloques (hardware)

```mermaid
flowchart LR
    subgraph IN[Entradas]
        BMP[BMP280<br/>temperatura<br/>I2C 0x76]
        BTN[Botón de emergencia<br/>GPIO16 + pull-up]
    end
    subgraph MCU[ESP32 Thing Plus · FreeRTOS · ESP-IDF 6.0.3]
        I2C[Periférico I2C]
        GPIOI[GPIO + interrupción<br/>flanco de bajada]
        LEDC[LEDC · PWM 50 Hz]
        GPIOO[GPIO salida]
        WIFI[Wi-Fi AP + HTTP]
    end
    subgraph OUT[Salidas]
        LV[LED verde · GPIO17]
        LR[LED rojo · GPIO27]
        Q[S8050] --> FAN[Ventilador]
        SRV[Servo SG90<br/>compuerta]
        WEB[Panel web<br/>celular / PC]
    end
    BMP --> I2C
    BTN --> GPIOI
    GPIOO --> LV
    GPIOO --> LR
    GPIOO -->|GPIO19 · 1 kΩ| Q
    LEDC -->|GPIO18| SRV
    WIFI --> WEB
```

### Conexiones

| Elemento | Pin ESP32 | Conexión |
|---|---|---|
| BMP280 SDA / SCL | GPIO21 / GPIO22 | VCC a 3V3, GND común |
| LED verde | GPIO17 | GPIO → 1 kΩ → ánodo; cátodo → GND |
| LED rojo | GPIO27 | GPIO → 1 kΩ → ánodo; cátodo → GND |
| Botón | GPIO16 | Una pata al GPIO, la otra a GND (pull-up interno activo) |
| Servo SG90 | GPIO18 (señal, naranjo) | Rojo → 5 V (VUSB), café → GND común |
| Ventilador | GPIO19 → 1 kΩ → base del S8050 | Emisor → GND; colector → (−) del ventilador; (+) del ventilador → 5 V. Diodo (1N4007 o 1N5819) en antiparalelo con el ventilador: cátodo a +5 V |

Por qué un transistor: un GPIO de la ESP32 entrega pocos mA a 3,3 V, y un ventilador consume del orden de 100 mA. El S8050 funciona como interruptor ("low side"): con 2,6 mA de base ((3,3 V − 0,7 V) / 1 kΩ) conmuta sin problema un ventilador pequeño. El diodo absorbe el pico de tensión que genera la bobina del motor al apagarse.

Por qué no se usan GPIO 0, 2, 5, 12 y 15: son pines de arranque (strapping) y cambian el modo de booteo según su nivel.

---

## 2. Arquitectura de software por capas

| Capa | Archivos | Responsabilidad |
|---|---|---|
| Aplicación | `fsm.c`, `control.c`, `main.c` (web) | Qué hacer: estados, transiciones, setpoint, panel |
| Sistema operativo | FreeRTOS (tareas, cola, mutex, sección crítica, ISR) | Cuándo y en qué orden: planificación por prioridades |
| Drivers | `bmp280.c`, `actuadores.c`, drivers de ESP-IDF (I2C, GPIO, LEDC) | Cómo hablar con el hardware |
| Hardware | ESP32, BMP280, LEDs, S8050, ventilador, SG90 | — |

`fsm.c` es C puro: no incluye nada de ESP-IDF. Por eso se compila y prueba en el PC (`tests/fsm_host.c`, prueba SIL) y el mismo archivo corre en la placa (prueba HIL).

---

## 3. Tareas, colas e interrupción

```mermaid
flowchart LR
    ISR([ISR botón<br/>xQueueSendToFrontFromISR]) -->|EV_BOTON al frente| COLA[(Cola de eventos<br/>8 mensajes)]
    TS[Tarea temperature<br/>prioridad 5 · cada 1 s] -->|EV_TEMP| COLA
    COLA --> TC[Tarea control<br/>prioridad 6<br/>FSM + actuadores]
    TS -->|mutex s_lock| SNAP[(Última lectura)]
    TC -->|sección crítica| INFO[(Estado FSM)]
    SNAP --> HTTP[Tarea HTTP de ESP-IDF<br/>/api/temp]
    INFO --> HTTP
    TC --> ACT[LEDs · ventilador · servo]
```

| Elemento | Prioridad | Cómo se activa | Qué hace | Recurso del que es dueño |
|---|---|---|---|---|
| ISR del botón | (hardware) | Flanco de bajada en GPIO16 | Anota la hora y pone `EV_BOTON` al frente de la cola. Nada más | — |
| `control` | 6 | Bloqueada en `xQueueReceive` hasta que llega un evento, o cada 250 ms | Antirrebote, calibración, filtro, FSM, salidas | FSM y todos los actuadores |
| `temperature` | 5 | Periódica, `xTaskDelayUntil` cada 1 s | Lee el BMP280 y envía `EV_TEMP` | Bus I2C |
| HTTP (ESP-IDF) | 5 | Cuando llega una petición | Responde `/api/temp` con la temperatura y el estado | — |
| Wi-Fi (ESP-IDF) | 23 | Interna del SDK | Pila de red | Radio |

### Patrones usados (Unidad 3)

1. **Máquina de estados dirigida por eventos**, en una sola tarea con `switch` (lo que recomendó el profe en la clase del 9-dic): `fsm_paso(estado, evento)` devuelve el estado siguiente y `fsm_salidas(estado)` dice qué hacer en cada estado.
2. **Productor–consumidor / pipeline**: sensor → cola → control (con una media móvil de 3 muestras antes de decidir).
3. **Interrupción diferida**: la ISR no controla nada; solo avisa por la cola con la API `...FromISR`. El trabajo lo hace la tarea `control`.
4. **Único dueño de cada recurso**: solo `temperature` toca el I2C y solo `control` toca los actuadores. Así no hay dos tareas escribiendo el mismo pin y no hace falta un mutex para los actuadores.
5. **Mutex y sección crítica** solo donde hay datos compartidos entre tareas: el mutex `s_lock` para la última lectura (sensor ↔ HTTP) y la sección crítica `taskENTER_CRITICAL` para el estado de la FSM (control ↔ HTTP).

### Por qué estas prioridades

- `control` (6) está sobre `temperature` (5) **por criticidad**: un botón de emergencia no puede esperar a que termine una lectura I2C. Como `control` pasa casi todo el tiempo bloqueada esperando la cola, no le quita CPU a nadie.
- El evento del botón entra **al frente de la cola** (`xQueueSendToFrontFromISR`): si hay lecturas esperando, la emergencia se procesa primero.
- La latencia real se mide y se imprime en el monitor: `latencia boton -> actuadores = ... us`.

---

## 4. Máquina de estados

```mermaid
stateDiagram-v2
    [*] --> INICIO
    INICIO --> OPERANDO: EV_LISTO (5 lecturas promediadas)
    OPERANDO --> ENFRIANDO: EV_TEMP y T ≥ SP_on
    ENFRIANDO --> OPERANDO: EV_TEMP y T ≤ SP_off
    INICIO --> EMERGENCIA: EV_BOTON
    OPERANDO --> EMERGENCIA: EV_BOTON
    ENFRIANDO --> EMERGENCIA: EV_BOTON
    FALLA --> EMERGENCIA: EV_BOTON
    EMERGENCIA --> OPERANDO: EV_BOTON (rearme)
    INICIO --> FALLA: EV_SIN_SENSOR
    OPERANDO --> FALLA: EV_SIN_SENSOR (3 s sin datos)
    ENFRIANDO --> FALLA: EV_SIN_SENSOR
    FALLA --> OPERANDO: EV_TEMP (el sensor volvió)
```

SP_on = temperatura ambiente + 1,50 °C (se calcula al arrancar). SP_off = SP_on − 0,50 °C (histéresis).

| Estado | LED verde | LED rojo | Ventilador | Servo |
|---|---|---|---|---|
| INICIO | Encendido | Encendido (prueba de lámpara) | OFF | 0° (cerrada) |
| OPERANDO | Encendido | Apagado | OFF | 0° |
| ENFRIANDO | Parpadeo | Apagado | **ON** | **90° (abierta)** |
| EMERGENCIA | Apagado | **Encendido fijo** | OFF | 0° |
| FALLA | Apagado | **Parpadeo** | OFF | 0° |

Reglas de diseño:
- El botón es **parada de emergencia** en todos los estados, salvo en EMERGENCIA, donde **rearma**.
- EMERGENCIA es **enclavado**: ninguna lectura ni falla lo saca; solo el operador.
- La lectura del sensor **sigue funcionando** en EMERGENCIA (se sigue viendo en la web), pero los actuadores quedan apagados.
- Un estado desconocido o límites incoherentes llevan a FALLA (lado seguro).
- Es una máquina de **Moore**: las salidas dependen solo del estado (`fsm_salidas`).

---

## 5. Requerimientos (propuesta para la tabla de la presentación)

| ID | Requerimiento | Tipo | Prioridad |
|---|---|---|---|
| R1 | Medir la temperatura del aire cada 1 s con resolución de 0,01 °C | F | Alta |
| R2 | Encender el ventilador y abrir la compuerta al superar el setpoint, y apagarlos 0,5 °C bajo él (histéresis) | F | Alta |
| R3 | Detener todos los actuadores al presionar el botón de emergencia, con enclavamiento y rearme manual | F | Alta |
| R4 | Indicar el estado con LEDs: verde = operativo, rojo = parada o falla | F | Media |
| R5 | Detectar la pérdida del sensor (más de 3 s sin datos) y pasar a estado seguro | F | Alta |
| R6 | Mostrar temperatura y estado en un panel web local | F | Media |
| NF1 | Latencia botón → actuadores apagados menor a 50 ms | NF | Alta |
| NF2 | Rutinas de interrupción cortas y sin bloqueos | NF | Alta |
| NF3 | Lógica de control portable y probada en PC (SIL) antes de la placa | NF | Media |
| NF4 | Compilar sin warnings (`-Werror`) con ESP-IDF 6.0.3 fijada | NF | Media |

---

## 6. Guion de la demo (prueba HIL)

1. Encender: ambos LEDs 1 s (prueba de lámpara); el monitor muestra "calibrando ambiente 1/5…5/5" y el setpoint.
2. OPERANDO: verde fijo, ventilador detenido, compuerta cerrada.
3. Calentar el BMP280 con los dedos (o con aire tibio): al pasar SP_on → ENFRIANDO: verde parpadea, ventilador ON, servo a 90°.
4. Soltar: el ventilador enfría el sensor; al bajar de SP_off → OPERANDO: todo se apaga solo. **Ese es el lazo cerrado.**
5. Presionar el botón: EMERGENCIA, rojo fijo, todo apagado. El monitor imprime la latencia en µs.
6. Calentar el sensor en EMERGENCIA: no pasa nada (enclavado). Presionar de nuevo: rearme a OPERANDO.
7. Desconectar SDA del BMP280: a los 3 s FALLA (rojo parpadea). Reconectar: vuelve a OPERANDO.
8. Mostrar la web (`http://192.168.4.1`): temperatura, estado y setpoint.

Limitación honesta: el ventilador solo acelera la vuelta a la temperatura ambiente, no enfría bajo ella. En el colector real, el mismo lazo controlará un calefactor (EV Final).

---

## 7. Preguntas probables y respuestas cortas

- **¿Por qué la ISR no apaga directamente el ventilador?** Porque una ISR debe ser corta y no tomar decisiones; además, si dos lugares escriben los actuadores, hay carreras. La ISR avisa por la cola y la tarea dueña actúa.
- **¿Por qué `xQueueSendToFrontFromISR` y no `xQueueSend`?** Dentro de una ISR no se puede bloquear ni usar la API normal; FreeRTOS tiene versiones `FromISR`. "ToFront" para que la emergencia no espere detrás de las lecturas.
- **¿Qué hace `portYIELD_FROM_ISR`?** Si la ISR despertó una tarea de mayor prioridad que la interrumpida, el cambio de contexto ocurre al salir de la ISR, sin esperar el próximo tick.
- **¿Cómo resolvieron el rebote del botón?** Por tiempo: se ignoran pulsaciones a menos de 300 ms de la anterior, comparando la hora que anota la ISR.
- **¿Por qué no hay mutex en los actuadores?** Porque tienen un único dueño (la tarea `control`). El mutex solo se usa donde dos tareas comparten datos.
- **¿Qué es la histéresis y por qué?** Dos umbrales (ON en SP_on, OFF en SP_off). Sin ella, el ventilador se prendería y apagaría muchas veces cuando T oscila alrededor del umbral.
- **¿Por qué control tiene mayor prioridad que el sensor?** Por criticidad (atiende la emergencia). Pasa casi todo el tiempo bloqueada, así que no acapara la CPU.
- **¿Qué es `xTaskDelayUntil` y por qué no `vTaskDelay`?** Mantiene un periodo fijo de 1 s medido desde el despertar anterior; `vTaskDelay` acumularía el tiempo de ejecución de la lectura.
- **¿Cómo generan el PWM del servo?** Con el periférico LEDC: un timer a 50 Hz con 14 bits, y el canal saca un pulso de 1 a 2 ms según el ángulo (datasheet del SG90).
- **¿Es seguro un botón de emergencia por software?** Para el prototipo sirve, pero en una máquina real la parada de emergencia debe cortar la energía por hardware (contacto normalmente cerrado), sin depender del microcontrolador. Queda como mejora para el colector real.
- **¿Qué pasa si se pierde el sensor?** A los 3 s sin lecturas, FALLA: todo apagado y el rojo parpadea. Al volver las lecturas, pasa a OPERANDO.
- **¿Dónde está el V-Model?** Requerimientos (sección 5) → diseño (secciones 1–4) → implementación → pruebas unitarias SIL (`tests/fsm_host.c`, 36 pruebas) → pruebas de integración HIL (guion de la demo).

---

## 8. Riesgos nuevos

| Riesgo | Prob. | Impacto | Mitigación |
|---|---|---|---|
| El servo provoca caídas de tensión y reinicia la ESP32 (brown-out) | Media | Alto | Alimentarlo de VUSB y, si hay, un condensador de 100–470 µF entre 5 V y GND cerca del servo |
| Pico inductivo del ventilador daña el S8050 | Media | Medio | Diodo en antiparalelo; conseguir 1N4007 o 1N5819 (no viene en el kit) |
| El ventilador consume más de lo que soporta el S8050 | Baja | Medio | Leer la etiqueta o medir; sobre unos 200 mA, usar dos resistencias de 1 kΩ en paralelo en la base, o un MOSFET de nivel lógico |
| Código que el equipo no domina | Media | Alto | Revisión archivo por archivo con las preguntas de la sección 7; cada integrante explica una parte |
