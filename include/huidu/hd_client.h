/* Session/command layer over an abstract hd_transport_t. No malloc: the
 * caller provides tx/rx buffers (rx >= HD_MIN_RX_BUF). Not thread-safe. */
#ifndef HUIDU_HD_CLIENT_H
#define HUIDU_HD_CLIENT_H

#include "huidu/hd_proto.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    hd_transport_t t;
    uint8_t guid[HD_GUID_LEN];
    uint32_t msg_id;
    uint8_t *tx; size_t tx_cap;
    uint8_t *rx; size_t rx_cap;
    uint32_t timeout_ms;   /* per attempt; LedArt uses 3000..4200 */
    uint8_t retries;       /* total attempts (LedArt: 5) */
    uint8_t last_status;   /* device status of the last reply */
} hd_client_t;

typedef struct {
    uint8_t guid[HD_GUID_LEN];
    uint8_t ip[4];
    hd_params_t params;
} hd_device_t;

/* seed: initial message id (any value, e.g. from a clock / RNG). */
int hd_client_init(hd_client_t *c, const hd_transport_t *t, uint8_t *tx, size_t tx_cap,
                   uint8_t *rx, size_t rx_cap, uint32_t seed);

/* Send one command and wait for its reply (same cmd + msg id), retrying.
 * On HD_OK *rep is valid until the next call. A non-zero device status
 * returns HD_ERR_DEVICE (status in c->last_status). */
int hd_client_transact(hd_client_t *c, uint8_t cmd, const uint8_t *payload, size_t n,
                       hd_reply_t *rep);

/* Discovery: the transport's peer must be the broadcast address (or a single
 * card). Collects distinct replies for window_ms (returns early once `max` found). Returns device count (>=0) or <0. */
int hd_discover(hd_client_t *c, hd_device_t *out, size_t max, uint32_t window_ms);

/* Address later commands to this device (sets GUID and transport peer). */
int hd_client_select(hd_client_t *c, const hd_device_t *d);

/* ---- device commands ---------------------------------------------------- */
int hd_get_params(hd_client_t *c, const uint8_t *masks, size_t n_masks, hd_params_t *out);
/* Device info (size, model, firmware, ...) using the discovery selector. */
int hd_get_info(hd_client_t *c, hd_params_t *out);
int hd_set_brightness(hd_client_t *c, unsigned percent);
int hd_screen_power(hd_client_t *c, int on);
int hd_set_time(hd_client_t *c, uint32_t local_epoch);
/* UNVERIFIED on hardware: semantics of `type`. */
int hd_reboot(hd_client_t *c, uint8_t type);

#ifdef __cplusplus
}
#endif
#endif
