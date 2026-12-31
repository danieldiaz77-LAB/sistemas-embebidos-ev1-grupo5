# Hito 3: montaje por fases de la maqueta del tubo

Prototipo de Daniel: ESP32 DevKit de 38 pines con USB-C (chip CP2102), BMP280, MAX6675 con termocupla K, pantalla OLED GME12864-11, escudo de relé para Wemos D1 mini (relé JQC-3FF-S-Z de 5 V), fuente regulable NEWRUIKE XCRK305MS, ventilador de 40 mm y 12 V, 3 LEDs y un pulsador.

Rama del firmware: `daniel/hito3-termocupla`, que parte de `edu/rele-ventilador`. El detalle de tareas, sincronización y máquina de estados está en `docs/hito3-arquitectura.md`, y el porqué de cada decisión en `docs/hito3-decisiones.md`.

## Pines

En esta placa los pines dicen "G" y el número: GPIO14 es `G14`.

| Componente | Pin del componente | Pin de la ESP32 | Nota |
|---|---|---|---|
| LED verde | ánodo (pata larga) | G17, con 220 Ω | cátodo a GND |
| LED rojo | ánodo | G27, con 220 Ω | cátodo a GND |
| LED amarillo | ánodo | G19, con 220 Ω | cátodo a GND; prende junto con el relé |
| Pulsador | una pata | G16 | la pata **en diagonal** a GND; pull-up interno |
| BMP280 | VCC / GND | 3V3 / GND | **nunca a 5 V** |
| BMP280 | SDA / SCL | G21 / G22 | dirección 0x76 |
| OLED GME12864-11 | VCC / GND | 3V3 / GND | **revisar el orden impreso**: algunas traen GND primero |
| OLED GME12864-11 | SDA / SCL | G21 / G22 | mismo bus que el BMP280 (dirección 0x3C) |
| MAX6675 | VCC / GND | 3V3 / GND | |
| MAX6675 | SCK / CS / SO | G14 / G25 / G26 | |
| Relé (escudo D1 mini) | 5V / GND | riel 5 V / GND | los otros 13 pines sin conectar |
| Relé (escudo D1 mini) | D1 | G19 | activo en alto (`VENTILADOR_NIVEL_ON = 1`) |
| Relé | COM / NO | (+) de la fuente / rojo del ventilador | NC libre |
| Ventilador | negro | (−) de la fuente | |

G18 queda libre: el servo de la compuerta se retiró (ver `docs/hito3-decisiones.md`).

Rieles de la protoboard: un riel de **3,3 V** (BMP280, MAX6675 y OLED) y otro de **5 V** (relé). Todos los GND van juntos.

**La fuente de 12 V no toca la protoboard ni la ESP32.** Solo se conecta al relé (COM) y al ventilador (negro). El relé aísla los dos circuitos.

Cuidado: en esta placa **TX y RX están entre G22 y G21**. Si un cable de I2C cae ahí, el monitor muestra caracteres raros y la placa no arranca bien.

## Cargar el firmware (WSL)

En PowerShell (cada vez que se conecta la placa):

```
usbipd attach --wsl --busid 2-3
```

En la terminal de WSL:

```
. ~/esp/esp-idf/export.sh
cd ~/sistemas-embebidos-hito3
idf.py set-target esp32        # solo la primera vez
idf.py -p /dev/ttyUSB0 flash monitor
```

- Si dice `Could not exclusively lock port`: hay otro monitor abierto. Cerrarlo con `Ctrl + ]`.
- Si se queda en `Connecting....`: mantener apretado el botón **BOOT** hasta que empiece a escribir.
- Para salir del monitor: `Ctrl + ]`.

## Fases

Desconecta el USB antes de mover cualquier cable. Prueba cada fase antes de pasar a la siguiente.

### Fase 1: placa, LEDs y pulsador ✅

| Qué hacer | Qué debe pasar |
|---|---|
| Encender | Verde y rojo encendidos (INICIO) |
| Esperar 3 s | Rojo parpadeando (FALLA, porque no hay sensores). Es correcto |
| Presionar el pulsador | Rojo fijo (EMERGENCIA) y `latencia boton -> actuadores = ... us` |

### Fase 2: BMP280 ✅

| Qué hacer | Qué debe pasar |
|---|---|
| Abrir el monitor | `chip_id=0x58` y `temperatura=2x.xx C` cada 1 s |
| Conectar el celular a la red `SBS-Grupo5` y abrir `http://192.168.4.1` | El panel muestra el ambiente; la termocupla todavía sin respuesta |

Sigue en FALLA porque todavía falta la termocupla.

### Fase 3: MAX6675 y termocupla, en la mesa (sin tubo) ✅

| Qué hacer | Qué debe pasar |
|---|---|
| Encender con la termocupla al aire | `tubo=xx.xx C`, parecido al ambiente |
| Esperar unos 6 s | `calibrando offset 1/5 … 5/5`, luego `INICIO -> OPERANDO` (verde fijo) |
| Calentar **solo la punta** de la termocupla | La temperatura del tubo y el delta suben |
| Soltar un cable de la termocupla | `termocupla abierta`; a los 3 s, FALLA |

Si al calentar la punta la temperatura **baja**, los cables + y − de la termocupla están invertidos. Si se calienta el BMP280 en vez de la termocupla, el delta **baja** (queda negativo) y nunca enfría.

**Importante:** el offset se mide al arrancar. Enciende siempre con la termocupla **fría**; si no, el offset sale mal y el umbral queda corrido.

### Fase 4: pantalla OLED ✅

| Qué hacer | Qué debe pasar |
|---|---|
| Encender con la pantalla conectada | En el monitor: `OLED lista`. La barra de arriba muestra `CALIBRANDO` y luego `OPERANDO` |
| Calentar la termocupla | El número grande (TUBO) y DT suben; al pasar 5,0 aparece `ENFRIANDO` y `VENTILADOR ON` |
| Presionar el pulsador | `EMERGENCIA` y abajo `BOTON = REARMAR` |
| Soltar un cable de la termocupla | `TC ABIERTA` y luego `FALLA` |
| Desconectar la pantalla | `OLED no responde`: el resto sigue funcionando; se reintenta cada 5 s |

Si no aparece nada: revisar VCC y GND (orden de los pines) y SDA/SCL. Si dice `OLED no responde en 0x3C`, probar con la dirección 0x3D en `oled.h`.

### Fase 5: relé sin la fuente de 12 V ✅

Conecta 5V, GND y D1 → G19. Todavía nada en los tornillos.

| Qué hacer | Qué debe pasar |
|---|---|
| Encender | El relé no hace clic (ventilador apagado) |
| Calentar hasta ENFRIANDO | Clic, LED del escudo encendido y amarillo encendido |
| Presionar el pulsador | Clic de vuelta: el relé se abre (EMERGENCIA) |

### Fase 6: ventilador con la fuente de 12 V ✅

Con **todo desenchufado**:

1. En la fuente: ajusta **12 V** y limita la corriente a unos **0,3 A** antes de conectar nada.
2. Apaga la fuente.
3. (+) de la fuente → COM del relé (tornillo del medio).
4. NO del relé → cable rojo del ventilador.
5. Cable negro del ventilador → (−) de la fuente.
6. Revisa que ningún cable de la fuente llegue a la protoboard. Las pinzas de la fuente, cubiertas con cinta aislante.

| Qué hacer | Qué debe pasar |
|---|---|
| Encender la ESP32 y la fuente | Ventilador detenido (OPERANDO) |
| Calentar hasta ENFRIANDO | El ventilador gira |
| Presionar el pulsador | El ventilador se detiene |

Si el ventilador gira apenas se enciende la fuente, los cables están en NC en vez de NO.

### Fase 7: maqueta del tubo (pendiente)

1. Probar que la termocupla mide bien **antes** de sellar.
2. Hacer el hoyo para la termocupla con una broca del diámetro de la vaina, a unos 8 cm del ventilador. La punta debe quedar al centro del tubo, sin tocar la pared.
3. Montar el ventilador con el adaptador impreso, soplando hacia adentro.
4. Sellar el hoyo con silicona.
5. BMP280 afuera del tubo, midiendo el aire de la sala.
6. Calor: secador de pelo a distancia en la entrada lateral, **bajo 50 °C** porque el PVC se ablanda.

## Evidencia para la EV4 (HIL)

Para cada fase: fecha, resultado, una foto y las líneas del monitor. Desde el panel, "Exportar CSV" descarga tubo, ambiente y ΔT con su tiempo, para graficar con y sin ventilador. Un video corto de la pantalla y el ventilador pasando de OPERANDO a ENFRIANDO y de vuelta es la evidencia más clara.

## Pruebas en el PC (SIL)

```
gcc -Imain tests/fsm_host.c main/fsm.c -o fsm && ./fsm          # 40/40
gcc -Imain tests/max6675_host.c -o max && ./max                 # 10/10
gcc -Imain tests/oled_host.c main/pantalla.c main/oled_gfx.c main/fsm.c -o oled && ./oled   # 13/13
node tests/logic.cjs                                            # panel web
```
