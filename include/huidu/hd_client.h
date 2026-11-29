/* Session/command layer over an abstract hd_transport_t. No malloc: the
 * caller provides tx/rx buffers (rx >= HD_MIN_RX_BUF). Not thread-safe. */
#ifndef HUIDU_HD_CLIENT_H
#define HUIDU_HD_CLIENT_H

#include "huidu/hd_proto.h"
#include "huidu/hd_text.h"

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
    uint16_t last_aux;     /* first LE u16 of that reply's payload (status 6: next chunk) */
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
/* Minimum tx buffer for file upload: chunk + 5-byte header + 30-byte frame. */
#define HD_MIN_TX_BUF (HD_CHUNK_SIZE + 5 + HD_REQ_OVERHEAD)

/* Upload a program/screen file (FILE_START/DATA/END, section 7.1). Needs
 * tx_cap >= HD_MIN_TX_BUF. Resumes at the chunk the card asks for (status 6). */
int hd_upload_file(hd_client_t *c, uint16_t file_id, const uint8_t *data, size_t len);

/* Set the card's logical size (SET_SCREEN_PARAMETER, 66-byte HS block).
 * UNVERIFIED on hardware; only needed if the stored size differs. */
int hd_set_screen_size(hd_client_t *c, uint16_t width, uint16_t height, unsigned brightness_percent);

/* Render `text` (built-in 5x7 font), build the program file in `work` and
 * upload it. work must hold the whole file: HD_FILE_OVERHEAD + bitmap
 * (e.g. 233 B for 32x16 static; ~4 B per text column for a scrolling marquee).
 * UNVERIFIED on hardware (file layout is from LedArt, never tested on a card). */
int hd_send_text(hd_client_t *c, const hd_text_opts_t *o, const char *text, uint8_t *work, size_t work_cap);

/* UNVERIFIED on hardware: semantics of `type`. */
int hd_reboot(hd_client_t *c, uint8_t type);

#ifdef __cplusplus
}
#endif
#endif
