/* Join Wi-Fi, find a Huidu card, show text. HARDWARE-UNTESTED, not compiled in CI. */
#include <stdio.h>
#include <string.h>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "nvs_flash.h"

#include "hd_port_esp.h"
#include "huidu/hd_client.h"

static const char *TAG = "huidu";
static EventGroupHandle_t s_wifi;
#define GOT_IP BIT0

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg; (void)data;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) esp_wifi_connect();
    else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) esp_wifi_connect();
    else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) xEventGroupSetBits(s_wifi, GOT_IP);
}

static void wifi_connect(void)
{
    wifi_config_t wc = {0};
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    s_wifi = xEventGroupCreate();
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL));
    strncpy((char *)wc.sta.ssid, CONFIG_HD_WIFI_SSID, sizeof wc.sta.ssid - 1);
    strncpy((char *)wc.sta.password, CONFIG_HD_WIFI_PASSWORD, sizeof wc.sta.password - 1);
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wc));
    ESP_ERROR_CHECK(esp_wifi_start());
    xEventGroupWaitBits(s_wifi, GOT_IP, pdFALSE, pdTRUE, portMAX_DELAY);
}

/* Static buffers: the library never allocates. */
static uint8_t tx[HD_MIN_TX_BUF], rx[HD_MIN_RX_BUF], work[4096];

void app_main(void)
{
    hd_esp_t port;
    hd_transport_t t;
    hd_client_t c;
    hd_device_t dev;
    hd_text_opts_t o;
    int r;

    ESP_ERROR_CHECK(nvs_flash_init());
    wifi_connect();

    if (hd_esp_udp_open(&port, &t, "255.255.255.255", HD_UDP_PORT, 1) != HD_OK) {
        ESP_LOGE(TAG, "socket"); return;
    }
    hd_client_init(&c, &t, tx, sizeof tx, rx, sizeof rx, esp_random());

    r = hd_discover(&c, &dev, 1, 3000);
    if (r != 1) { ESP_LOGE(TAG, "no card found (%d)", r); return; }
    ESP_LOGI(TAG, "card %u.%u.%u.%u model %u %ux%u fw '%s'", dev.ip[0], dev.ip[1], dev.ip[2], dev.ip[3],
             hd_guid_model(dev.guid), dev.params.width, dev.params.height, dev.params.firmware);
    hd_client_select(&c, &dev);

    hd_text_opts_default(&o, dev.params.width ? dev.params.width : 32, dev.params.height ? dev.params.height : 16);
    r = hd_send_text(&c, &o, CONFIG_HD_TEXT, work, sizeof work);
    ESP_LOGI(TAG, "send_text -> %d (status %u)", r, c.last_status);
    hd_esp_close(&port);
}
