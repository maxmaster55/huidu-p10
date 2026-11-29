#include "huidu/hd_client.h"

#include <string.h>

int hd_client_init(hd_client_t *c, const hd_transport_t *t, uint8_t *tx, size_t tx_cap,
                   uint8_t *rx, size_t rx_cap, uint32_t seed)
{
    if (!c || !t || !t->send || !t->recv || !t->now_ms || !tx || !rx) return HD_ERR_ARG;
    if (rx_cap < HD_MIN_RX_BUF) return HD_ERR_BUF;
    memset(c, 0, sizeof *c);
    c->t = *t;
    c->tx = tx; c->tx_cap = tx_cap;
    c->rx = rx; c->rx_cap = rx_cap;
    c->msg_id = seed;
    c->timeout_ms = 3000;
    c->retries = 5;
    return HD_OK;
}

/* Wait until deadline for a valid reply matching cmd+msg id. */
static int wait_reply(hd_client_t *c, uint8_t cmd, uint32_t msg_id, uint32_t timeout_ms,
                      hd_reply_t *rep, uint8_t src_ip[4])
{
    uint32_t start = c->t.now_ms(c->t.ctx);
    for (;;) {
        uint32_t el = c->t.now_ms(c->t.ctx) - start;
        int n;
        if (el >= timeout_ms) return HD_ERR_TIMEOUT;
        n = c->t.recv(c->t.ctx, c->rx, c->rx_cap, timeout_ms - el, src_ip);
        if (n < 0) return HD_ERR_IO;
        if (n == 0) return HD_ERR_TIMEOUT;
        if (hd_parse_reply(c->rx, (size_t)n, rep) == HD_OK && rep->cmd == cmd && rep->msg_id == msg_id)
            return HD_OK;
        /* stray/foreign datagram: keep waiting */
    }
}

/* payload = p1 || p2 (p2 may be NULL) */
static int transact2(hd_client_t *c, uint8_t cmd, const uint8_t *p1, size_t n1,
                     const uint8_t *p2, size_t n2, hd_reply_t *rep)
{
    unsigned attempt;
    uint32_t id = ++c->msg_id;
    int len = hd_build_request2(c->tx, c->tx_cap, cmd, c->guid, id, p1, n1, p2, n2);
    if (len < 0) return len;
    for (attempt = 0; attempt < c->retries; attempt++) {
        int r;
        if (c->t.send(c->t.ctx, c->tx, (size_t)len) < 0) return HD_ERR_IO;
        r = wait_reply(c, cmd, id, c->timeout_ms, rep, NULL);
        if (r == HD_ERR_TIMEOUT) continue;
        if (r != HD_OK) return r;
        c->last_status = rep->status;
        c->last_aux = (uint16_t)(rep->payload_len >= 2 ? (rep->payload[0] | (rep->payload[1] << 8)) : 0);
        if (rep->status == HD_STATUS_CHECKSUM_ERROR) continue; /* app resends */
        return rep->status == HD_STATUS_OK ? HD_OK : HD_ERR_DEVICE;
    }
    return HD_ERR_TIMEOUT;
}

int hd_client_transact(hd_client_t *c, uint8_t cmd, const uint8_t *payload, size_t n,
                       hd_reply_t *rep)
{
    return transact2(c, cmd, payload, n, NULL, 0, rep);
}

int hd_discover(hd_client_t *c, hd_device_t *out, size_t max, uint32_t window_ms)
{
    uint8_t pl[16];
    size_t found = 0;
    uint32_t start, id = ++c->msg_id;
    int plen, len;
    if (!out || max == 0) return HD_ERR_ARG;
    plen = hd_pl_get_params(pl, sizeof pl, HD_MASK_DISCOVERY, sizeof HD_MASK_DISCOVERY);
    len = hd_build_request(c->tx, c->tx_cap, HD_CMD_GET_PARAMETERS, NULL, id, pl, (size_t)plen);
    if (len < 0) return len;
    if (c->t.send(c->t.ctx, c->tx, (size_t)len) < 0) return HD_ERR_IO;
    start = c->t.now_ms(c->t.ctx);
    for (;;) {
        hd_reply_t rep;
        uint8_t ip[4] = {0, 0, 0, 0};
        uint32_t el = c->t.now_ms(c->t.ctx) - start;
        int r;
        size_t i;
        if (el >= window_ms) break;
        r = wait_reply(c, HD_CMD_GET_PARAMETERS, id, window_ms - el, &rep, ip);
        if (r == HD_ERR_TIMEOUT) break;
        if (r != HD_OK) return r;
        if (rep.status != HD_STATUS_OK) continue;
        for (i = 0; i < found; i++)
            if (memcmp(out[i].guid, rep.guid, HD_GUID_LEN) == 0) break;
        if (i < found) continue;
        memcpy(out[found].guid, rep.guid, HD_GUID_LEN);
        memcpy(out[found].ip, ip, 4);
        if (hd_parse_params(rep.payload, rep.payload_len, &out[found].params) != HD_OK)
            memset(&out[found].params, 0, sizeof out[found].params);
        found++;
        if (found == max) break; /* caller wants no more: don't wait out the window */
    }
    return (int)found;
}

int hd_client_select(hd_client_t *c, const hd_device_t *d)
{
    if (!c || !d) return HD_ERR_ARG;
    memcpy(c->guid, d->guid, HD_GUID_LEN);
    if (c->t.set_peer) return c->t.set_peer(c->t.ctx, d->ip) < 0 ? HD_ERR_IO : HD_OK;
    return HD_OK;
}

int hd_get_params(hd_client_t *c, const uint8_t *masks, size_t n_masks, hd_params_t *out)
{
    uint8_t pl[16];
    hd_reply_t rep;
    int r, n = hd_pl_get_params(pl, sizeof pl, masks, n_masks);
    if (n < 0) return n;
    r = hd_client_transact(c, HD_CMD_GET_PARAMETERS, pl, (size_t)n, &rep);
    if (r != HD_OK) return r;
    return hd_parse_params(rep.payload, rep.payload_len, out);
}

int hd_get_info(hd_client_t *c, hd_params_t *out)
{
    return hd_get_params(c, HD_MASK_DISCOVERY, sizeof HD_MASK_DISCOVERY, out);
}

static int simple(hd_client_t *c, uint8_t cmd, const uint8_t *pl, int n)
{
    hd_reply_t rep;
    if (n < 0) return n;
    return hd_client_transact(c, cmd, pl, (size_t)n, &rep);
}

int hd_set_brightness(hd_client_t *c, unsigned percent)
{
    uint8_t pl[15];
    return simple(c, HD_CMD_SET_LUMINANCE, pl, hd_pl_brightness(pl, sizeof pl, percent));
}

int hd_screen_power(hd_client_t *c, int on)
{
    uint8_t pl[9];
    return simple(c, HD_CMD_SET_SPECIFIED_PARAM, pl, hd_pl_screen_power(pl, sizeof pl, on));
}

int hd_set_time(hd_client_t *c, uint32_t local_epoch)
{
    uint8_t pl[14];
    return simple(c, HD_CMD_SET_TIME, pl, hd_pl_time(pl, sizeof pl, local_epoch));
}

int hd_reboot(hd_client_t *c, uint8_t type)
{
    uint8_t pl[2];
    return simple(c, HD_CMD_REBOOT, pl, hd_pl_reboot(pl, sizeof pl, type));
}

int hd_set_screen_size(hd_client_t *c, uint16_t width, uint16_t height, unsigned brightness_percent)
{
    uint8_t pl[66];
    return simple(c, HD_CMD_SET_SCREEN_PARAMETER, pl,
                  hd_pl_screen_params(pl, sizeof pl, width, height, brightness_percent, 0));
}

static void nap(hd_client_t *c, uint32_t ms)
{
    if (c->t.sleep_ms) c->t.sleep_ms(c->t.ctx, ms);
}

/* One upload frame, retrying while the card reports SYSTEM_BUSY. */
static int upload_step(hd_client_t *c, uint8_t cmd, const uint8_t *hdr, size_t hn,
                       const uint8_t *data, size_t dn, uint32_t busy_wait_ms, unsigned busy_tries)
{
    hd_reply_t rep;
    int r;
    for (;;) {
        r = transact2(c, cmd, hdr, hn, data, dn, &rep);
        if (r == HD_ERR_DEVICE && c->last_status == HD_STATUS_SYSTEM_BUSY && busy_tries--) {
            nap(c, busy_wait_ms);
            continue;
        }
        return r;
    }
}

int hd_upload_file(hd_client_t *c, uint16_t file_id, const uint8_t *data, size_t len)
{
    uint8_t hdr[5];
    size_t chunks = (len + HD_CHUNK_SIZE - 1) / HD_CHUNK_SIZE, idx = 0;
    unsigned budget;
    int r;
    if (!c || !data || len == 0 || chunks > 0xFFFFu) return HD_ERR_ARG;
    if (c->tx_cap < HD_MIN_TX_BUF) return HD_ERR_BUF;

    hd_pl_file_start(hdr, sizeof hdr, file_id, (uint16_t)chunks);
    r = upload_step(c, HD_CMD_FILE_START, hdr, 5, NULL, 0, 10000, 1);
    if (r != HD_OK) return r;

    budget = (unsigned)chunks * 2 + 8; /* bound the total number of resends */
    while (idx < chunks) {
        size_t off = idx * HD_CHUNK_SIZE, n = len - off < HD_CHUNK_SIZE ? len - off : HD_CHUNK_SIZE;
        hd_pl_file_data_hdr(hdr, sizeof hdr, file_id, (uint16_t)idx);
        r = upload_step(c, HD_CMD_FILE_DATA, hdr, 5, data + off, n, 100, 5);
        if (r == HD_OK) { idx++; continue; }
        if (r == HD_ERR_DEVICE && c->last_status == HD_STATUS_SERIAL_NUMBER_ERROR && c->last_aux < chunks && budget--) {
            idx = c->last_aux; /* card tells us where to resume */
            continue;
        }
        return r;
    }
    hd_pl_file_end(hdr, sizeof hdr, file_id);
    return upload_step(c, HD_CMD_FILE_END, hdr, 3, NULL, 0, 100, 5);
}

int hd_send_text(hd_client_t *c, const hd_text_opts_t *o, const char *text, uint8_t *work, size_t work_cap)
{
    int n = hd_text_build_file(work, work_cap, o, text);
    if (n < 0) return n;
    return hd_upload_file(c, o->file_id, work, (size_t)n);
}
