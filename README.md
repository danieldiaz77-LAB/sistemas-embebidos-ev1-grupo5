# Monitor de temperatura con ESP32 · EV1

Proyecto del Grupo 5 para Programación de Sistemas Embebidos. La demo obtiene temperatura mediante I2C y la muestra por puerto serie y en una página web alojada en la ESP32. El panel incluye gráfico, estado de la lectura y exportación CSV.

## Hardware y conexiones

La placa reportada es una ESP32 DevKit de 38 pines, USB-C y puente CP2102, con chip ESP32-D0WD-V3 y 4 MB de flash. La identificación exacta del módulo debe comprobarse en su serigrafía. El firmware también funciona en la SparkFun ESP32 Thing Plus (16 MB de flash); en esa placa el SDA es el pin serigrafiado **21**, no el marcado "23/SDA".

| Sensor | ESP32 |
| --- | --- |
| VCC | 3V3 |
| GND | GND |
| SDA | GPIO21 |
| SCL | GPIO22 |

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

El periodo objetivo de lectura es de 2 segundos. Una muestra de más de 6 segundos se considera desactualizada. El navegador conserva hasta 300 muestras; el historial no se guarda permanentemente en la placa.

## Organización

- `main/main.c`: tarea de adquisición, estado compartido, Wi-Fi y servidor HTTP.
- `main/bmp280.c` y `main/bmp280.h`: identificación, calibración y lectura del sensor.
- `dashboard.html`: interfaz web.
- `main/web_page.h`: interfaz incorporada al firmware.
- `embed_web.py`: generación del archivo anterior.
- `tests/`: pruebas de lógica y del driver con periféricos simulados.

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

Esta entrega mide y visualiza temperatura ambiente. No implementa todavía PID, control de RPM, calefactor ni máquina de estados de seguridad del sistema final. El sensor ambiental de la demo no sustituye la termocupla prevista en el anteproyecto. La exactitud necesita contrastarse con una referencia independiente.

## Referencias

- Bosch Sensortec: hojas de datos de BMP280 y BME280, registros y compensación de temperatura.
- Espressif: documentación de ESP-IDF para ESP32, I2C, Wi-Fi, HTTP y FreeRTOS.
