set(R ../../../..)
idf_component_register(
    SRCS main.c ../../pacman_marquee.c
         ${R}/src/hd_proto.c ${R}/src/hd_text.c ${R}/src/hd_font5x7.c ${R}/src/hd_client.c
         ${R}/ports/esp-idf/hd_port_esp.c
    INCLUDE_DIRS . ../.. ${R}/include ${R}/ports/esp-idf
    REQUIRES esp_wifi esp_netif esp_event nvs_flash esp_driver_uart esp_driver_gpio esp_timer esp_system lwip)
