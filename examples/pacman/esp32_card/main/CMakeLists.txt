set(R ../../../..)
set(H /home/rocky/projects/huidu-p10)
idf_component_register(
    SRCS main.c arabic_screen.c
         ${H}/src/hd_proto.c ${H}/src/hd_text.c ${H}/src/hd_font5x7.c ${H}/src/hd_client.c
         ${H}/src/hd_layout.c ${H}/src/hd_render.c ${H}/src/hd_shape.c ${H}/src/hd_bidi.c
         ${H}/src/hd_utf8.c ${H}/src/hd_font.c ${H}/src/hd_unidata.c
         ${H}/src/fonts/hd_font_arabic12.c ${H}/src/fonts/hd_font_latin8.c ${H}/src/fonts/hd_font_unifont16.c
         ${H}/ports/esp-idf/hd_port_esp.c
    INCLUDE_DIRS . ${H}/include ${H}/src ${H}/ports/esp-idf
    REQUIRES esp_wifi esp_http_client esp_netif esp_event nvs_flash esp_driver_uart esp_driver_gpio esp_timer esp_system lwip)
