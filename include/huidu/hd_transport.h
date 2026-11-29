/* Abstract transport: the core never touches sockets or clocks directly. */
#ifndef HUIDU_HD_TRANSPORT_H
#define HUIDU_HD_TRANSPORT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Error codes shared by the whole library (negative = failure). */
typedef enum {
    HD_OK = 0,
    HD_ERR_ARG = -1,      /* bad argument */
    HD_ERR_BUF = -2,      /* caller buffer too small */
    HD_ERR_IO = -3,       /* transport send/recv failed */
    HD_ERR_TIMEOUT = -4,  /* no (complete) reply in time */
    HD_ERR_PROTO = -5,    /* malformed frame / bad CRC / unexpected reply */
    HD_ERR_DEVICE = -6    /* device answered with an error status */
} hd_err_t;

/* A byte-stream (TCP) or datagram (UDP) channel, supplied by a port.
 * All callbacks receive `ctx`. */
typedef struct hd_transport {
    void *ctx;
    /* Send len bytes. Return bytes sent (>0) or <0 on error. */
    int (*send)(void *ctx, const uint8_t *buf, size_t len);
    /* Receive up to cap bytes (one datagram), waiting at most timeout_ms.
     * If src_ip is non-NULL, store the sender's IPv4 address (4 bytes,
     * network order) there. Return bytes read (>0), 0 on timeout, <0 on error. */
    int (*recv)(void *ctx, uint8_t *buf, size_t cap, uint32_t timeout_ms, uint8_t src_ip[4]);
    /* Redirect later send() calls to this IPv4 address (UDP). May be NULL
     * for fixed-peer transports. Return 0 or <0. */
    int (*set_peer)(void *ctx, const uint8_t ip[4]);
    /* Monotonic milliseconds (wraps at 2^32). */
    uint32_t (*now_ms)(void *ctx);
    /* Optional: block for ms (used for busy back-off). NULL = no waiting. */
    void (*sleep_ms)(void *ctx, uint32_t ms);
} hd_transport_t;

#ifdef __cplusplus
}
#endif
#endif
