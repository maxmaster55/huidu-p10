/* ESP-IDF (lwIP sockets) port: builds an hd_transport_t over UDP. */
#ifndef HD_PORT_ESP_H
#define HD_PORT_ESP_H

#include "huidu/hd_transport.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int fd;
    uint32_t dst_ip_be;   /* destination IPv4, network byte order */
    uint16_t port;
} hd_esp_t;

/* Open a UDP socket towards dotted-quad `ip` (use "255.255.255.255" to
 * discover). Requires Wi-Fi/netif to be up already. */
int hd_esp_udp_open(hd_esp_t *p, hd_transport_t *t, const char *ip, uint16_t port, int broadcast);
void hd_esp_close(hd_esp_t *p);

#ifdef __cplusplus
}
#endif
#endif
