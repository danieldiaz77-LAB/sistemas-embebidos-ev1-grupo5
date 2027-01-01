# Lazo cerrado de temperatura con ESP32 · Hito 3

Proyecto del Grupo 5 para Programación de Sistemas Embebidos: prototipo a escala del colector SBS. La ESP32 mide cada 1 s el aire de la sala (BMP280, I2C) y el aire dentro de un tubo de PVC (termocupla K con MAX6675, SPI). Cuando el tubo queda 5 °C más caliente que la sala, una máquina de estados enciende un ventilador de 12 V a través de un relé, y lo apaga cuando la diferencia baja a 4,5 °C (histéresis). Un botón de emergencia por interrupción detiene el ventilador (enclavado, rearme manual). Tres LEDs, una pantalla OLED y un panel web alojado en la ESP32 muestran el estado.

**Hito 3:**
- Tareas, eventos, sincronización, conexiones y máquina de estados: [`docs/hito3-arquitectura.md`](docs/hito3-arquitectura.md).
- Decisiones del equipo y por qué: [`docs/hito3-decisiones.md`](docs/hito3-decisiones.md).
- Montaje por fases y pruebas en la placa: [`docs/hito3-montaje.md`](docs/hito3-montaje.md).

**Hito 2 (EV2), como referencia:** [`docs/arquitectura.md`](docs/arquitectura.md) y [`docs/pruebas.md`](docs/pruebas.md).

## Hardware y conexiones

El firmware funciona en la ESP32 DevKit de 38 pines (prototipo de Daniel) y en la SparkFun ESP32 Thing Plus (prototipo de Eduardo): los números de GPIO son los mismos. Todos los pines están definidos en `main/board_pins.h`; la tabla completa, con el porqué de cada pin, está en `docs/hito3-arquitectura.md`.

| Elemento | ESP32 | Notas |
| --- | --- | --- |
| BMP280 VCC / GND | 3V3 / GND | |
| BMP280 SDA / SCL | GPIO21 / GPIO22 | I2C, dirección 0x76 |
| OLED SSD1306 SDA / SCL | GPIO21 / GPIO22 | Mismo bus I2C, dirección 0x3C; VCC a 3V3 |
| MAX6675 SCK / CS / SO | GPIO14 / GPIO25 / GPIO26 | SPI de solo lectura; VCC a 3V3 |
| LED verde | GPIO17 | Con 220 Ω en serie |
| LED rojo | GPIO27 | Con 220 Ω en serie |
| LED amarillo | GPIO19 | Con 220 Ω en serie; se prende junto con el relé |
| Botón de emergencia | GPIO16 | A GND; pull-up interno |
| Relé (señal) | GPIO19 | `VENTILADOR_NIVEL_ON`: 1 para el escudo D1 mini (Daniel), 0 para el HL-52S (Eduardo) |
| Ventilador de 12 V | Contactos COM y NO del relé | Fuente de 12 V con límite de 0,3 A; nunca toca la ESP32 |

El firmware utiliza la dirección I2C `0x76` y admite los identificadores `0x58` (BMP280) y `0x60` (BME280). El identificador se imprime como `chip_id` al inicializar el sensor. Solo se utiliza la medición de temperatura. Las resistencias pull-up internas están desactivadas: el bus necesita pull-ups a 3,3 V, normalmente presentes en el módulo; comprobarlas antes de agregar otras.

## Entorno

El proyecto usa **ESP-IDF directamente** (sin PlatformIO ni Arduino), con la estructura estándar: código en `main/`, configuración en `sdkconfig.defaults` y tabla de particiones en `partitions.csv`.

- **Versión de referencia: ESP-IDF v6.0.3.** Todo el equipo debe usar la misma versión; un cambio de versión se acuerda y se anota aquí.
- Instalación: extensión oficial *ESP-IDF* de VS Code o el instalador de Espressif. En WSL 2 hay que adjuntar la placa a la distribución con `usbipd`.
- En Linux, el usuario debe pertenecer al grupo `dialout` para acceder al puerto serie.

`sdkconfig.defaults` fija flash de 4 MB (válido para placas de 4 MB o más) y la tabla de particiones propia, con 2 MB para la aplicación. `sdkconfig` se genera localmente y no se versiona.

## Compilar y cargar

Desde una terminal con el entorno de ESP-IDF cargado (*ESP-IDF: Open ESP-IDF Terminal* en VS Code), en la carpeta del proyecto:

```bash
idf.py --version
idf.py set-target esp32      # solo la primera vez
idf.py build
idf.py -p /dev/ttyUSB0 flash monitor
```

Cambiar `/dev/ttyUSB0` por el puerto detectado. Para salir del monitor: `Ctrl+]`. Si se modifica `sdkconfig.defaults`, borrar `sdkconfig` y ejecutar `idf.py fullclean` para que la configuración nueva se aplique.

## Panel web

1. Encender la placa y comprobar el arranque en el monitor serie.
2. Conectarse a la red Wi-Fi `SBS-Grupo5`, con clave `ColectorG5!`.
3. Abrir la dirección HTTP indicada en el monitor; con la configuración de red predeterminada es `http://192.168.4.1`.

La clave corresponde exclusivamente al punto de acceso de demostración, no a una red doméstica. La ESP32 crea una red local sin acceso a Internet. El panel se sirve desde la placa y no usa servicios externos. `/api/temp` devuelve el estado y la temperatura en centésimas de grado.

El periodo de lectura es de 1 segundo. El panel muestra el tubo y el ambiente en dos curvas, la diferencia (ΔT), el offset, el umbral y el estado de la máquina de estados. "Exportar CSV" descarga ambiente, tubo y ΔT. El navegador conserva hasta 300 muestras; el historial no se guarda permanentemente en la placa.

## Organización

- `main/main.c`: tareas `temperature` (BMP280 y pantalla) y `termocupla` (MAX6675), estado compartido, Wi-Fi y servidor HTTP.
- `main/control.c`: tarea `control` (dueña de la FSM y de los actuadores), cola de eventos, ISR del botón, offset y cálculo de la diferencia.
- `main/fsm.c` y `main/fsm.h`: máquina de estados en C puro (sin ESP-IDF), probada en el PC.
- `main/actuadores.c`: LEDs y relé del ventilador (GPIO).
- `main/max6675.c`, `main/max6675.h` y `main/max6675_decode.h`: lectura de la termocupla por SPI.
- `main/oled.c` y `main/oled.h`: pantalla SSD1306 por I2C.
- `main/oled_gfx.c`, `main/pantalla.c`: dibujo de la pantalla en C puro, probado en el PC.
- `main/board_pins.h`: único lugar con números de pin.
- `main/idf_component.yml`: fija ESP-IDF 6.0.3 (otra versión detiene el build).
- `main/bmp280.c` y `main/bmp280.h`: identificación, calibración y lectura del sensor.
- `dashboard.html`: interfaz web.
- `main/web_page.h`: interfaz incorporada al firmware.
- `embed_web.py`: generación del archivo anterior.
- `tests/`: pruebas de lógica, del driver y de la FSM con periféricos simulados.

## Pruebas en el PC (SIL)

```bash
gcc -std=c11 -Wall -Wextra -Werror -Imain tests/fsm_host.c main/fsm.c -o /tmp/fsm_host && /tmp/fsm_host
gcc -std=c11 -Wall -Wextra -Werror -Imain tests/max6675_host.c -o /tmp/max && /tmp/max
gcc -std=c11 -Wall -Wextra -Werror -Imain tests/oled_host.c main/pantalla.c main/oled_gfx.c main/fsm.c -o /tmp/oled && /tmp/oled
```

Resultados esperados: `40/40`, `10/10` y `13/13`.

Si se edita `dashboard.html`, ejecutar `python3 embed_web.py` antes de compilar. El archivo generado se incluye para permitir la compilación directa del proyecto.

## Pruebas

Las pruebas en la placa del hito 3 (montaje por fases, latencias y mediciones) están en `docs/hito3-montaje.md` y `docs/hito3-arquitectura.md`.

Pruebas aisladas en Linux, con Node.js y GCC:

```bash
node tests/logic.cjs
gcc -std=c11 -Wall -Wextra -Werror -Wshadow -Wformat=2 -fsanitize=undefined,address -Itests/stubs -Imain tests/sensor_host.c main/bmp280.c -o /tmp/ev1-sensor-test
ASAN_OPTIONS=detect_leaks=0 /tmp/ev1-sensor-test
```

La prueba de JavaScript simula el DOM. La prueba de C simula I2C y comprueba compensación, errores y reintentos; no sustituye una prueba física. `detect_leaks=0` desactiva únicamente LeakSanitizer para entornos restringidos. `tests/dashboard.cjs` es una prueba adicional para Playwright con Chromium; requiere instalar esas herramientas y no forma parte de la compilación del firmware.

## Alcance y límites

Esta versión mide dos temperaturas y controla el ventilador por encendido y apagado, con una máquina de estados e histéresis. No implementa PID, velocidad variable del ventilador, control de RPM ni calefactor. El servo de la compuerta del hito 2 se retiró. La termocupla tiene un error típico de ±2 °C: el offset corrige la diferencia entre los dos sensores, pero la exactitud absoluta necesita contrastarse con una referencia independiente.

## Referencias

- Bosch Sensortec: hojas de datos de BMP280 y BME280, registros y compensación de temperatura.
- Maxim Integrated: hoja de datos del MAX6675 (conversor de termocupla K, SPI).
- Solomon Systech: hoja de datos del SSD1306 (controlador de la pantalla OLED).
- Espressif: documentación de ESP-IDF para ESP32, I2C, Wi-Fi, HTTP y FreeRTOS.
