#include "hd_port_esp.h"

#include <string.h>
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/inet.h"
#include "lwip/sockets.h"

static int esp_send(void *ctx, const uint8_t *buf, size_t len)
{
    hd_esp_t *p = (hd_esp_t *)ctx;
    struct sockaddr_in to;
    memset(&to, 0, sizeof to);
    to.sin_family = AF_INET;
    to.sin_port = htons(p->port);
    to.sin_addr.s_addr = p->dst_ip_be;
    int n = sendto(p->fd, buf, len, 0, (struct sockaddr *)&to, sizeof to);
    return n < 0 ? HD_ERR_IO : n;
}

static int esp_recv(void *ctx, uint8_t *buf, size_t cap, uint32_t timeout_ms, uint8_t src_ip[4])
{
    hd_esp_t *p = (hd_esp_t *)ctx;
    fd_set rs;
    struct timeval tv;
    struct sockaddr_in from;
    socklen_t fl = sizeof from;
    int r, n;
    FD_ZERO(&rs);
    FD_SET(p->fd, &rs);
    tv.tv_sec = (time_t)(timeout_ms / 1000);
    tv.tv_usec = (suseconds_t)((timeout_ms % 1000) * 1000);
    r = select(p->fd + 1, &rs, NULL, NULL, &tv);
    if (r < 0) return HD_ERR_IO;
    if (r == 0) return 0;
    n = recvfrom(p->fd, buf, cap, 0, (struct sockaddr *)&from, &fl);
    if (n < 0) return HD_ERR_IO;
    if (src_ip) memcpy(src_ip, &from.sin_addr.s_addr, 4);
    return n;
}

static void esp_sleep(void *ctx, uint32_t ms)
{
    (void)ctx;
    vTaskDelay(pdMS_TO_TICKS(ms));
}

static int esp_set_peer(void *ctx, const uint8_t ip[4])
{
    memcpy(&((hd_esp_t *)ctx)->dst_ip_be, ip, 4);
    return HD_OK;
}

static uint32_t esp_now(void *ctx)
{
    (void)ctx;
    return (uint32_t)(esp_timer_get_time() / 1000);
}

int hd_esp_udp_open(hd_esp_t *p, hd_transport_t *t, const char *ip, uint16_t port, int broadcast)
{
    int on = 1;
    if (!p || !t || !ip) return HD_ERR_ARG;
    memset(p, 0, sizeof *p);
    p->port = port;
    if (inet_pton(AF_INET, ip, &p->dst_ip_be) != 1) return HD_ERR_ARG;
    p->fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (p->fd < 0) return HD_ERR_IO;
    if (broadcast) setsockopt(p->fd, SOL_SOCKET, SO_BROADCAST, &on, sizeof on);
    t->ctx = p; t->send = esp_send; t->recv = esp_recv; t->set_peer = esp_set_peer; t->now_ms = esp_now; t->sleep_ms = esp_sleep;
    return HD_OK;
}

void hd_esp_close(hd_esp_t *p)
{
    if (p && p->fd >= 0) { close(p->fd); p->fd = -1; }
}
