# Lazo cerrado de temperatura con ESP32 · EV2

Proyecto del Grupo 5 para Programación de Sistemas Embebidos: prototipo a escala del colector SBS. La ESP32 mide la temperatura del aire (BMP280, I2C) cada 1 s; una máquina de estados enciende un ventilador y abre una compuerta (servo SG90) cuando la temperatura supera el setpoint, y los apaga con histéresis. Un botón de emergencia por interrupción detiene los actuadores (enclavado, rearme manual) y dos LEDs muestran el estado. La temperatura y el estado se ven por puerto serie y en un panel web alojado en la ESP32.

**Diseño completo (bloques, tareas, sincronización, máquina de estados, requerimientos y guion de la demo): [`docs/arquitectura.md`](docs/arquitectura.md).**

**Resultados de las pruebas en la placa y conexiones en la protoboard: [`docs/pruebas.md`](docs/pruebas.md).**

## Hardware y conexiones

La placa del prototipo es la **SparkFun ESP32 Thing Plus** (ESP32 con 16 MB de flash). En esa placa el SDA es el pin serigrafiado **21**, no el marcado "23/SDA". El firmware también funciona en la ESP32 DevKit de 38 pines usada en la EV1.

Todos los pines están definidos en `main/board_pins.h`.

| Elemento | ESP32 | Notas |
| --- | --- | --- |
| BMP280 VCC / GND | 3V3 / GND | |
| BMP280 SDA / SCL | GPIO21 / GPIO22 | I2C, dirección 0x76 |
| LED verde | GPIO17 | Con 220 Ω en serie |
| LED rojo | GPIO27 | Con 220 Ω en serie |
| Botón de emergencia | GPIO16 | A GND; pull-up interno |
| Servo SG90 (señal) | GPIO18 | Alimentación a 5 V (VUSB), GND común |
| Relé HL-52S (In1) | GPIO19 | Se activa con nivel bajo; módulo alimentado a 5 V |
| Ventilador | Contactos COM y NO del relé | De 12 V, alimentado a 5 V |
| LED amarillo | GPIO19 | De 3V3 al GPIO19 con 220 Ω; indica la orden de enfriar |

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

El periodo de lectura es de 1 segundo. El panel muestra además el estado de la máquina de estados y el setpoint (ventilador ON / OFF). El navegador conserva hasta 300 muestras; el historial no se guarda permanentemente en la placa.

## Organización

- `main/main.c`: tarea de adquisición (`temperature`), estado compartido, Wi-Fi y servidor HTTP.
- `main/control.c`: tarea `control` (dueña de la FSM y de los actuadores), cola de eventos e ISR del botón.
- `main/fsm.c` y `main/fsm.h`: máquina de estados en C puro (sin ESP-IDF), probada en el PC.
- `main/actuadores.c`: LEDs, ventilador (GPIO) y servo (PWM con LEDC).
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
```

Resultado esperado: `45/45 pruebas OK`.

Si se edita `dashboard.html`, ejecutar `python3 embed_web.py` antes de compilar. El archivo generado se incluye para permitir la compilación directa del proyecto.

## Pruebas

El equipo confirmó una prueba funcional de esta versión en su placa. No se adjuntan registros de esa sesión, por lo que no se atribuyen resultados específicos de precisión, duración ni recuperación ante fallos.

Pruebas aisladas en Linux, con Node.js y GCC:

```bash
node tests/logic.cjs
gcc -std=c11 -Wall -Wextra -Werror -Wshadow -Wformat=2 -fsanitize=undefined,address -Itests/stubs -Imain tests/sensor_host.c main/bmp280.c -o /tmp/ev1-sensor-test
ASAN_OPTIONS=detect_leaks=0 /tmp/ev1-sensor-test
```

La prueba de JavaScript simula el DOM. La prueba de C simula I2C y comprueba compensación, errores y reintentos; no sustituye una prueba física. `detect_leaks=0` desactiva únicamente LeakSanitizer para entornos restringidos. `tests/dashboard.cjs` es una prueba adicional para Playwright con Chromium; requiere instalar esas herramientas y no forma parte de la compilación del firmware.

## Alcance y límites

Esta versión mide la temperatura y controla el ventilador y la compuerta con una máquina de estados e histéresis. No implementa PID, velocidad variable del ventilador, control de RPM ni calefactor. El sensor ambiental de la demo no sustituye la termocupla prevista en el anteproyecto. La exactitud necesita contrastarse con una referencia independiente.

## Referencias

- Bosch Sensortec: hojas de datos de BMP280 y BME280, registros y compensación de temperatura.
- Espressif: documentación de ESP-IDF para ESP32, I2C, Wi-Fi, HTTP y FreeRTOS.
