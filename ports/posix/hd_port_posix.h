/* POSIX socket port: builds hd_transport_t over TCP or UDP. */
#ifndef HD_PORT_POSIX_H
#define HD_PORT_POSIX_H

#include "huidu/hd_transport.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int fd;
    int is_udp;
    /* UDP only: destination used by send(). */
    unsigned char dst[32];
    unsigned dst_len;
} hd_posix_t;

/* Connect a TCP stream. Fills *t (t->ctx = p). Returns HD_OK or <0. */
int hd_posix_tcp_open(hd_posix_t *p, hd_transport_t *t, const char *host, uint16_t port);

/* Open a UDP socket sending to host:port. broadcast!=0 enables SO_BROADCAST.
 * local_port!=0 binds that local port (needed to receive replies on a fixed port). */
int hd_posix_udp_open(hd_posix_t *p, hd_transport_t *t, const char *host, uint16_t port,
                      int broadcast, uint16_t local_port);

void hd_posix_close(hd_posix_t *p);

#ifdef __cplusplus
}
#endif
#endif
