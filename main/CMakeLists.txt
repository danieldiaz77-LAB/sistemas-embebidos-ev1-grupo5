idf_component_register(SRCS "main.c" "bmp280.c" "fsm.c" "actuadores.c" "control.c" "max6675.c" "oled.c" "oled_gfx.c" "pantalla.c"
    INCLUDE_DIRS "."
    REQUIRES esp_driver_i2c esp_driver_spi esp_driver_gpio esp_wifi esp_netif esp_event esp_http_server nvs_flash esp_timer esp_system esp_hw_support)

# Curso: warnings como errores solo en nuestro codigo, no en las dependencias del SDK.
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror -Wshadow -Wformat=2)