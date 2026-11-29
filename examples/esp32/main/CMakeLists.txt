idf_component_register(SRCS main.c layout_demo.c
                       INCLUDE_DIRS .
                       REQUIRES huidu-p10 esp_wifi esp_netif esp_event nvs_flash)
