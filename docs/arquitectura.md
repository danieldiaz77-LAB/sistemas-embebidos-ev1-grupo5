# Arquitectura EV2 — Lazo cerrado de temperatura (Grupo 5)

> **Documento del hito 2 (EV2).** En el hito 3 se agregó la termocupla, el control pasó a la diferencia tubo − ambiente y se retiró el servo. Ver `docs/hito3-arquitectura.md` y `docs/hito3-decisiones.md`.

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
        LA[LED amarillo<br/>orden de enfriar]
        REL[Relé HL-52S] --> FAN[Ventilador]
        SRV[Servo SG90<br/>compuerta]
        WEB[Panel web<br/>celular / PC]
    end
    BMP --> I2C
    BTN --> GPIOI
    GPIOO --> LV
    GPIOO --> LR
    GPIOO -->|GPIO19 · activo en bajo| REL
    GPIOO -->|GPIO19 · activo en bajo| LA
    LEDC -->|GPIO18| SRV
    WIFI --> WEB
```

### Conexiones

| Elemento | Pin ESP32 | Conexión |
|---|---|---|
| BMP280 SDA / SCL | GPIO21 / GPIO22 | VCC a 3V3, GND común |
| LED verde | GPIO17 | GPIO → 220 Ω → ánodo; cátodo → GND |
| LED rojo | GPIO27 | GPIO → 220 Ω → ánodo; cátodo → GND |
| Botón | GPIO16 | Una pata al GPIO, la otra a GND (pull-up interno activo) |
| Servo SG90 | GPIO18 (señal, naranjo) | Rojo → 5 V (VUSB), café → GND común |
| Relé HL-52S (canal 1) | GPIO19 → In1 | Vcc → 5 V (VUSB), Gnd → GND común, jumper JDVcc–Vcc puesto. **Se activa con nivel bajo:** 0 = cerrado (gira), 1 = abierto (detenido) |
| Ventilador | Contactos del relé | 5 V → COM; NO → (+) del ventilador; (−) del ventilador → GND |
| LED amarillo | GPIO19 | 3V3 → 220 Ω → ánodo; cátodo → GPIO19. Enciende con el pin en 0, igual que el relé |

Por qué un relé: un GPIO de la ESP32 entrega pocos mA a 3,3 V y no puede alimentar un ventilador. El relé es un interruptor mecánico que el GPIO acciona a través de un optoacoplador y un transistor que ya vienen en el módulo, junto con el diodo de la bobina. Sus contactos están aislados del circuito de control, así que el ventilador puede usar otra fuente (por ejemplo, 12 V) sin que esa tensión llegue a la ESP32.

Límite del relé: solo sirve para encender y apagar, que es lo que necesita el control con histéresis. No admite PWM, porque es mecánico: tarda milisegundos en conmutar y se desgasta con cada ciclo. La velocidad variable requiere un MOSFET de nivel lógico en su lugar.

Polaridad en el código: `VENTILADOR_NIVEL_ON` en `board_pins.h` (0 para este relé, 1 para un transistor o MOSFET). `actuadores_init()` escribe el nivel de apagado antes de configurar el pin como salida, para no dar una orden de encendido al arrancar.

El LED amarillo indica la **orden** de enfriar, no que el ventilador esté girando.

Resistencia de los LEDs: con 220 Ω la corriente es de unos 6 mA en el rojo ((3,3 V − 2,0 V) / 220 Ω) y unos 5 mA en el verde, bajo lo que entrega un GPIO de forma segura.

Ventilador disponible: es de 12 V DC. A 5 V gira más lento pero arranca (probado el 12-dic), así que se usa a 5 V para el prototipo.

Por qué no se usan GPIO 0, 2, 5, 12 y 15: son pines de arranque (strapping) y cambian el modo de booteo según su nivel.

Posición en la protoboard (64 filas): la placa ocupa las filas 48–63 (pines izquierdos en la columna B, derechos en la H) y los componentes van en las filas 34–45. Las filas 46 y 47 quedan bajo la antena. El detalle agujero por agujero y el diagrama están en `docs/pruebas.md`.

---

## 2. Arquitectura de software por capas

| Capa | Archivos | Responsabilidad |
|---|---|---|
| Aplicación | `fsm.c`, `control.c`, `main.c` (web) | Qué hacer: estados, transiciones, setpoint, panel |
| Sistema operativo | FreeRTOS (tareas, cola, mutex, sección crítica, ISR) | Cuándo y en qué orden: planificación por prioridades |
| Drivers | `bmp280.c`, `actuadores.c`, drivers de ESP-IDF (I2C, GPIO, LEDC) | Cómo hablar con el hardware |
| Hardware | ESP32, BMP280, LEDs, relé HL-52S, ventilador, SG90 | — |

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

Máquina de estados dirigida por eventos + productor–consumidor (pipeline) + dueño único de cada recurso. El porqué de cada uno está en las secciones 4 y 5.

### Por qué estas prioridades

- `control` (6) está sobre `temperature` (5) **por criticidad**: un botón de emergencia no puede esperar a que termine una lectura I2C. Como `control` pasa casi todo el tiempo bloqueada esperando la cola, no le quita CPU a nadie.
- El evento del botón entra **al frente de la cola** (`xQueueSendToFrontFromISR`): si hay lecturas esperando, la emergencia se procesa primero.
- La latencia real se mide y se imprime en el monitor: `latencia boton -> actuadores = ... us`.

---

## 4. Sincronización entre tareas y recursos compartidos

> **A cargo de explicarlo: Daniel.** Edu también tiene que poder responderlo: es la pregunta más probable del profe.

La primera decisión fue **minimizar los recursos compartidos**: cada recurso tiene un **dueño único** y, si solo una tarea lo toca, no hay carrera posible ni hace falta un mecanismo. Solo donde dos tareas comparten un dato se usa una primitiva del RTOS, la más simple que sirve en cada caso.

| Recurso | Escribe | Lee | Mecanismo | Archivo |
|---|---|---|---|---|
| Bus I2C (BMP280) | Tarea `temperature` | — | Ninguno: dueño único | `main.c` |
| LEDs, ventilador, servo | Tarea `control` | — | Ninguno: dueño único | `actuadores.c`, `control.c` |
| Estado de la FSM (`estado`) | Tarea `control` | — | Ninguno: variable local de la tarea | `control.c` |
| Eventos (temperatura y botón) | `temperature` y la ISR del botón | Tarea `control` | **Cola** `s_cola`, 8 mensajes | `control.c` |
| Última lectura (`s_data`, 6 campos) | Tarea `temperature` | Tarea HTTP | **Mutex** `s_lock` | `main.c` |
| Estado para la web (`s_info`, 3 enteros) | Tarea `control` | Tarea HTTP | **Sección crítica** `taskENTER_CRITICAL(&s_mux)` | `control.c` |

No se usan semáforos binarios (ver "Por qué no…").

### La cola: comunicación y sincronización a la vez

La tarea `control` queda **bloqueada** en `xQueueReceive` (estado *Blocked*, sin usar CPU) hasta que:
- la tarea del sensor manda `EV_TEMP` con `xQueueSend`, al final de la cola;
- la ISR del botón manda `EV_BOTON` con `xQueueSendToFrontFromISR`, **al frente**;
- pasan 250 ms sin eventos (despertar para el parpadeo y para vigilar el sensor).

Una sola cola deja **una sola fila ordenada de eventos**: la FSM los procesa de a uno y nunca hay dos eventos cambiando el estado a la vez. Cada mensaje lleva datos (temperatura, hora exacta), que sirven para el antirrebote y para medir la latencia.

### El mutex: un dato de varios campos

`s_data` tiene temperatura, hora, secuencia, errores, chip y código de error. Sin protección, el HTTP podría leer a mitad de una escritura (la temperatura nueva con la hora vieja). El mutex garantiza una copia coherente.

- **Mutex y no semáforo binario:** el mutex de FreeRTOS tiene **herencia de prioridad**. Si una tarea de baja prioridad tiene el mutex y una de alta lo espera, la de baja sube temporalmente para terminar rápido. Así se evita la **inversión de prioridad**; un semáforo binario no lo hace.
- **Robustez:** las dos tareas esperan como máximo 100 ms. El HTTP responde `503` si no lo consigue; el sensor lo anota y sigue. Nadie queda bloqueado para siempre.

### La sección crítica: solo tres enteros

`s_info` (estado, SP_on, SP_off) se copia en pocos ciclos; un mutex sería más pesado que la operación. `taskENTER_CRITICAL` deshabilita las interrupciones en el núcleo actual y el *spinlock* `s_mux` cubre el otro núcleo (la ESP32 tiene dos). Regla: dentro de una sección crítica **nunca** se llama a algo que bloquee o tarde; solo hay asignaciones.

### Por qué no…

- **…un semáforo binario para el botón:** solo avisa "ocurrió", sin datos. La tarea `control` tendría que esperar dos cosas a la vez (semáforo y cola de temperaturas), lo que obliga a *queue sets* o a revisar por turnos. Con la cola hay un único punto de espera y el evento trae su hora. Ambas opciones son válidas; la cola es más simple para alimentar una FSM.
- **…un mutex para los actuadores:** el riesgo de dos tareas moviendo el mismo PWM se evita por diseño: solo `control` los toca. Un mutex agregaría espera sin beneficio.
- **…que la ISR apague el ventilador:** una ISR debe ser corta y no decidir; además habría dos lugares escribiendo los actuadores, lo que rompe el dueño único y abre una carrera.

### Bloqueo mutuo y límites conocidos

- **Deadlock imposible:** ninguna tarea toma dos locks a la vez.
- **Límite conocido:** si la cola estuviera llena, la ISR no podría encolar y **se perdería la pulsación**. No ocurre en la práctica (la cola se llenaría solo si `control` estuviera trabada más de 8 s, que ya sería una falla grave). Mejora propuesta: una bandera de respaldo que la ISR active además de encolar.

> Frase para la presentación: "Minimizamos los recursos compartidos con un dueño único para el I2C y los actuadores. Las tareas se comunican por una cola de eventos que alimenta la máquina de estados; la ISR del botón solo encola el evento al frente con la API FromISR. Donde sí se comparte un dato usamos un mutex, con herencia de prioridad, para la lectura del sensor, y una sección crítica para los tres enteros de estado que consulta la web."

---

## 5. Patrón de diseño: máquina de estados

> **A cargo de explicarlo: Edu.** Daniel también tiene que poder responderlo.

### Qué patrón elegimos

Una **máquina de estados finita dirigida por eventos**, en **una sola tarea con `switch`**, separando la transición (`fsm_paso`: estado + evento → estado siguiente) de las acciones (`fsm_salidas`: qué hace cada estado). Es una máquina de **Moore**: las salidas dependen solo del estado. Se combina con otros dos patrones vistos en clase:
- **Productor–consumidor / pipeline** para los datos: sensor → cola → filtro (media móvil) → FSM.
- **Dueño único** de cada recurso (sección 4).

El profe lo planteó así en la clase del 9-dic: una FSM puede ser una sola tarea con un `switch`, los cambios de estado pueden venir de una interrupción por una cola, y los patrones se pueden mezclar ("una máquina de estado con un pipeline").

### Por qué este patrón

1. **El problema es modal.** El sistema se comporta distinto según el modo: la misma entrada significa cosas diferentes. El botón **detiene** en OPERANDO pero **rearma** en EMERGENCIA; una temperatura alta prende el ventilador en OPERANDO pero se **ignora** en EMERGENCIA. Eso es exactamente lo que modela una FSM.
2. **Los requerimientos se traducen directo a estados.** R2 (ventilador con histéresis) → OPERANDO ⇄ ENFRIANDO; R3 (emergencia enclavada) → EMERGENCIA; R5 (falla del sensor) → FALLA; R4 (indicación) → la tabla de `fsm_salidas`.
3. **Es verificable.** Cada combinación estado × evento tiene una respuesta definida, y se prueba en el PC sin placa: `tests/fsm_host.c`, 45 pruebas (SIL del V-Model).
4. **Es segura por construcción.** Un estado desconocido o límites incoherentes llevan a FALLA; las salidas de los estados de parada tienen siempre el ventilador apagado, y una prueba lo verifica para cada estado.
5. **Es legible y se comunica bien.** El diagrama de estados es el código: quien lee `fsm.c` ve el mismo `switch` que el diagrama.
6. **Es extensible.** El calefactor y el PID de la EV Final entran como un estado nuevo (CALENTANDO) o como acciones dentro de uno existente, sin tocar la tarea del sensor ni los drivers.
7. **Es portable.** `fsm.c` es C puro, sin ESP-IDF: el mismo archivo corre en el PC y en la placa.

### Alternativas que descartamos

| Alternativa | Por qué no, por ahora |
|---|---|
| Superloop con `if` y banderas | Sin estructura: las banderas quedan repartidas, es difícil de probar y de razonar sobre la seguridad |
| Un estado por tarea (como en el satélite Suchai) | El profe advirtió que complica la sincronización entre tareas; recomendó una sola tarea con `switch` |
| FSM por tabla (estado × evento → acción) | Más genérica y escalable, pero para 5 estados y 4 eventos el `switch` es más claro de leer y de defender. Si crecen los estados, se migra |
| Patrón State con punteros a función | Más abstracción de la necesaria en C para 5 estados (ver la equivalencia abajo) |
| Patrón de comandos | Sirve cuando llegan comandos desde una terminal o estación (el caso del satélite). Aquí las únicas entradas son un sensor y un botón. Queda para la EV Final si la web envía comandos (cambiar el setpoint) |
| Pipeline solo | Procesa flujos de datos, pero no tiene modos ni enclavamiento; lo usamos solo para la parte de datos |

### Equivalencia con el patrón State (GoF)

El patrón State visto en clase y nuestro `switch` resuelven lo mismo; cambia solo la forma de escribirlo en el código:

| Patrón State | Nuestro código |
|---|---|
| **Context** (guarda el estado actual y le delega el trabajo) | La tarea `control`, con su variable `estado` |
| **Interfaz State** (`doThis()`, `doThat()`) | `fsm_paso()` (transición) y `fsm_salidas()` (acciones) |
| **ConcreteStates** (una clase por estado) | Un `case` del `switch` por estado |
| Un estado pide el cambio con `context.changeState()` | `fsm_paso()` devuelve el estado siguiente y `control` lo guarda |
| Flecha que vuelve al mismo estado ("Command: stop" en rojo) | Evento ignorado: `fsm_paso()` devuelve el mismo estado |
| "Timeout" del semáforo | `EV_SIN_SENSOR` (3 s sin lecturas) |

Como la transición y las acciones ya están separadas, pasar a punteros a función sería un cambio mecánico si los estados crecen.

### Moore y no Mealy

En Moore las salidas dependen solo del estado, así que todo lo que hace cada estado está en **una tabla** (`fsm_salidas`) y se verifica estado por estado. En Mealy las salidas dependen además del evento, y quedarían repartidas en las transiciones.

### El diagrama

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
    INICIO --> FALLA: EV_SIN_SENSOR
    OPERANDO --> FALLA: EV_SIN_SENSOR (3 s sin datos)
    ENFRIANDO --> FALLA: EV_SIN_SENSOR
    state retomar <<choice>>
    EMERGENCIA --> retomar: EV_BOTON (rearme)
    FALLA --> retomar: EV_TEMP (el sensor volvió)
    retomar --> ENFRIANDO: [T > SP_off]
    retomar --> OPERANDO: [T ≤ SP_off]
```

SP_on = temperatura ambiente + 1,50 °C (se calcula al arrancar). SP_off = SP_on − 0,50 °C (histéresis). El setpoint se calcula una sola vez: ni el rearme ni la vuelta del sensor lo recalculan. Si se rearma antes de terminar la calibración (todavía sin setpoint), vuelve a INICIO.

### Salida de las paradas: punto de decisión (cambio del 16-dic)

**El problema.** Antes, el rearme llevaba siempre a OPERANDO y la siguiente lectura decidía, comparando con SP_on. Por eso a veces se veía OPERANDO y a veces ENFRIANDO. Peor aún: si la temperatura estaba **dentro de la banda de histéresis** (entre SP_off y SP_on), se quedaba en OPERANDO aunque antes de la emergencia estuviera enfriando. La histéresis es memoria: dentro de la banda, solo el estado dice si el ventilador debe estar prendido, y la emergencia borraba esa memoria. A FALLA le pasaba lo mismo cuando volvía el sensor.

**La regla.** Al salir de una parada (rearme de EMERGENCIA o vuelta del sensor en FALLA), la máquina pasa por un **punto de decisión** (pseudoestado *choice* de UML, el rombo). No es un estado: no tiene salidas, el sistema nunca se queda ahí y se evalúa al instante con la temperatura **actual** (filtrada), no con lo que hacía antes de la parada:

- T > SP_off → **ENFRIANDO**: retoma el trabajo hasta llegar al setpoint.
- T ≤ SP_off → **OPERANDO**.

Las dos condiciones no se superponen y cubren todas las temperaturas, así que no queda ningún caso sin definir. Se compara con SP_off y no con SP_on: dentro de la banda, el sistema sigue enfriando hasta llegar al punto de apagado, igual que si nunca se hubiera detenido.

Ejemplo con 24,00 °C de ambiente (SP_on = 25,50, SP_off = 25,00):

| T al rearmar | Antes | Ahora |
|---|---|---|
| 26,0 °C | OPERANDO y, 1 s después, ENFRIANDO | ENFRIANDO de inmediato |
| 25,2 °C (en la banda) | Se quedaba en OPERANDO ❌ | ENFRIANDO hasta bajar a 25,00 |
| 24,8 °C | OPERANDO | OPERANDO |

**Detalles que lo hacen robusto:**
- El sensor sigue midiendo en EMERGENCIA, así que el filtro llega al rearme con lecturas frescas.
- Si el sensor murió durante la emergencia, la vigilancia de `control.c` corre en la misma vuelta del ciclo, **antes** de aplicar las salidas: pasa directo a FALLA sin alcanzar a prender el ventilador.
- El monitor imprime `retoma con T=… (SP_off=…)` en cada salida de una parada, como evidencia en la demo.

**Límite conocido.** El rearme vuelve a poner el sistema en marcha por sí solo. En una máquina real, las normas de parada de emergencia (ISO 13850, IEC 60204-1) piden que el rearme **no** rearranque la máquina: se necesita una segunda orden de arranque. Mejora para la EV Final: rearme a un estado de espera con todo apagado y un segundo pulso para arrancar, que pase por este mismo punto de decisión.

### Tabla de transiciones (estado × evento)

Cada combinación tiene respuesta definida. ◇ = punto de decisión.

| Estado \ Evento | EV_LISTO | EV_TEMP | EV_BOTON | EV_SIN_SENSOR |
|---|---|---|---|---|
| INICIO | OPERANDO | INICIO (calibrando) | EMERGENCIA | FALLA |
| OPERANDO | OPERANDO | T ≥ SP_on → ENFRIANDO; si no, OPERANDO | EMERGENCIA | FALLA |
| ENFRIANDO | ENFRIANDO | T ≤ SP_off → OPERANDO; si no, ENFRIANDO | EMERGENCIA | FALLA |
| EMERGENCIA | EMERGENCIA | EMERGENCIA (enclavada) | ◇ (sin setpoint → INICIO) | EMERGENCIA |
| FALLA | FALLA | ◇ | EMERGENCIA | FALLA |

| Estado | LED verde | LED rojo | Ventilador | Servo |
|---|---|---|---|---|
| INICIO | Encendido | Encendido (prueba de lámpara) | OFF | 0° (cerrada) |
| OPERANDO | Encendido | Apagado | OFF | 0° |
| ENFRIANDO | Parpadeo | Apagado | **ON** | **90° (abierta)** |
| EMERGENCIA | Apagado | **Encendido fijo** | OFF | 0° |
| FALLA | Apagado | **Parpadeo** | OFF | 0° |

Reglas de diseño:
- El botón es **parada de emergencia** en todos los estados, salvo en EMERGENCIA, donde **rearma**.
- Al salir de una parada (EMERGENCIA o FALLA) se decide con la temperatura actual: T > SP_off → ENFRIANDO; si no, OPERANDO. El setpoint no se recalcula.
- EMERGENCIA es **enclavado**: ninguna lectura ni falla lo saca; solo el operador.
- La lectura del sensor **sigue funcionando** en EMERGENCIA (se sigue viendo en la web), pero los actuadores quedan apagados.
- Un estado desconocido o límites incoherentes llevan a FALLA (lado seguro).
- Es una máquina de **Moore**: las salidas dependen solo del estado (`fsm_salidas`).

---

## 6. Requerimientos (propuesta para la tabla de la presentación)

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

## 7. Guion de la demo (prueba HIL)

1. Encender: ambos LEDs 1 s (prueba de lámpara); el monitor muestra "calibrando ambiente 1/5…5/5" y el setpoint.
2. OPERANDO: verde fijo, ventilador detenido, compuerta cerrada.
3. Calentar el BMP280 con los dedos (o con aire tibio): al pasar SP_on → ENFRIANDO: verde parpadea, ventilador ON, servo a 90°.
4. Soltar: el ventilador enfría el sensor; al bajar de SP_off → OPERANDO: todo se apaga solo. **Ese es el lazo cerrado.**
5. Presionar el botón: EMERGENCIA, rojo fijo, todo apagado. El monitor imprime la latencia en µs.
6. Calentar el sensor en EMERGENCIA: no pasa nada (enclavado). Presionar de nuevo con el sensor todavía caliente: rearme **directo a ENFRIANDO** (punto de decisión). El monitor imprime `retoma con T=…`.
7. Repetir, esperando a que baje de SP_off antes de rearmar: rearme a OPERANDO.
8. Desconectar SDA del BMP280: a los 3 s FALLA (rojo parpadea). Reconectar: vuelve a OPERANDO o a ENFRIANDO según la temperatura de esa lectura.
9. Mostrar la web (`http://192.168.4.1`): temperatura, estado y setpoint.

Limitación honesta: el ventilador solo acelera la vuelta a la temperatura ambiente, no enfría bajo ella. En el colector real, el mismo lazo controlará un calefactor (EV Final).

---

## 8. Preguntas probables y respuestas cortas

- **¿Por qué la ISR no apaga directamente el ventilador?** Porque una ISR debe ser corta y no tomar decisiones; además, si dos lugares escriben los actuadores, hay carreras. La ISR avisa por la cola y la tarea dueña actúa.
- **¿Por qué `xQueueSendToFrontFromISR` y no `xQueueSend`?** Dentro de una ISR no se puede bloquear ni usar la API normal; FreeRTOS tiene versiones `FromISR`. "ToFront" para que la emergencia no espere detrás de las lecturas.
- **¿Qué hace `portYIELD_FROM_ISR`?** Si la ISR despertó una tarea de mayor prioridad que la interrumpida, el cambio de contexto ocurre al salir de la ISR, sin esperar el próximo tick.
- **¿Cómo resolvieron el rebote del botón?** Por tiempo: se ignoran pulsaciones a menos de 300 ms de la anterior, comparando la hora que anota la ISR.
- **¿Por qué no hay mutex en los actuadores?** Porque tienen un único dueño (la tarea `control`). El mutex solo se usa donde dos tareas comparten datos.
- **¿Por qué un mutex y no un semáforo binario para `s_data`?** Por la herencia de prioridad, que evita la inversión de prioridad.
- **¿Por qué una cola y no un semáforo para el botón?** Para tener un único punto de espera en `control` y que el evento traiga su hora.
- **¿Por qué una máquina de estados?** Porque el problema es modal: la misma entrada (el botón, una temperatura alta) significa cosas distintas según el estado.
- **¿Qué es la histéresis y por qué?** Dos umbrales (ON en SP_on, OFF en SP_off). Sin ella, el ventilador se prendería y apagaría muchas veces cuando T oscila alrededor del umbral.
- **¿Por qué control tiene mayor prioridad que el sensor?** Por criticidad (atiende la emergencia). Pasa casi todo el tiempo bloqueada, así que no acapara la CPU.
- **¿Qué es `xTaskDelayUntil` y por qué no `vTaskDelay`?** Mantiene un periodo fijo de 1 s medido desde el despertar anterior; `vTaskDelay` acumularía el tiempo de ejecución de la lectura.
- **¿Por qué el ventilador no usa PWM?** Porque lo conmuta un relé, que es mecánico y no lo soporta. Para el control con histéresis basta con encender y apagar. La velocidad variable necesita un MOSFET de nivel lógico.
- **¿Por qué el GPIO19 en 0 enciende el ventilador?** Porque el módulo de relé se activa con nivel bajo. La polaridad está en un solo lugar: `VENTILADOR_NIVEL_ON`, en `board_pins.h`.
- **¿Cómo generan el PWM del servo?** Con el periférico LEDC: un timer a 50 Hz con 14 bits, y el canal saca un pulso de 1 a 2 ms según el ángulo (datasheet del SG90).
- **¿Es seguro un botón de emergencia por software?** Para el prototipo sirve, pero en una máquina real la parada de emergencia debe cortar la energía por hardware (contacto normalmente cerrado), sin depender del microcontrolador. Queda como mejora para el colector real.
- **¿Qué pasa si se pierde el sensor?** A los 3 s sin lecturas, FALLA: todo apagado y el rojo parpadea. Al volver las lecturas, se decide con esa lectura: ENFRIANDO si T > SP_off, si no OPERANDO.
- **¿A dónde vuelve después de la emergencia, y por qué?** A donde diga la temperatura actual, no a donde estaba: T > SP_off → ENFRIANDO, si no OPERANDO. Así se elimina el caso ambiguo dentro de la banda de histéresis, y la respuesta es siempre la misma para la misma temperatura.
- **¿Por qué SP_off y no SP_on?** Para que, dentro de la banda, retome el enfriamiento hasta el punto de apagado, igual que si nunca se hubiera detenido.
- **¿El rombo es un estado más?** No. Es un pseudoestado de decisión: no tiene salidas, el sistema nunca se queda ahí y no está en el `enum`. En el código es la función `retomar()` de `fsm.c`.
- **¿El rearme vuelve a arrancar la máquina?** Sí, y lo declaramos como límite: las normas piden una segunda orden de arranque. Es la mejora propuesta para la EV Final.
- **¿Dónde está el V-Model?** Requerimientos (sección 6) → diseño (secciones 1–5) → implementación → pruebas unitarias SIL (`tests/fsm_host.c`, 45 pruebas) → pruebas de integración HIL (guion de la demo).

---

## 9. Riesgos nuevos

| Riesgo | Prob. | Impacto | Mitigación |
|---|---|---|---|
| El servo provoca caídas de tensión y reinicia la ESP32 (brown-out) | Media | Alto | Alimentarlo de VUSB y, si hay, un condensador de 100–470 µF entre 5 V y GND cerca del servo |
| Firmware anterior con el relé conectado: la polaridad queda al revés y el ventilador gira en OPERANDO y en EMERGENCIA | Media | Alto | Cargar siempre la versión con `VENTILADOR_NIVEL_ON`; revisar al arrancar que en OPERANDO el ventilador esté detenido |
| El ventilador es de 12 V y a 5 V gira lento | Alta | Bajo | Alimentarlo con una fuente de 12 V a través de los contactos del relé, sin pasar por la protoboard ni por la ESP32 |
| Código que el equipo no domina | Media | Alto | Revisión archivo por archivo con las preguntas de la sección 8; cada integrante explica una parte |
