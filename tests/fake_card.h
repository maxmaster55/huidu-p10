/* In-process fake Huidu card behind an hd_transport_t, with fault injection
 * and request logging. Independent reply builder (does not use hd_proto.c). */
#ifndef FAKE_CARD_H
#define FAKE_CARD_H
#include <string.h>
#include "hd_test.h"
#include "huidu/hd_client.h"

static const uint8_t GUID[16] = {0x10, 0xff, 0x12, 0x6e, 0x14, 0x15, 0x16, 0x7a,
                                 0x58, 0x19, 0x01, 0x1b, 0x1c, 0x1d, 0x00, 0x01};

typedef struct {
    uint32_t clock;
    uint8_t out[1024]; size_t out_len;   /* pending reply datagram */
    int drop_next;                       /* swallow N requests (no reply) */
    int corrupt_next;                    /* reply with bad checksum N times */
    int status_next; int status_times;   /* reply with this status N times */
    unsigned sent;
    uint8_t last_cmd; uint8_t last_payload[64]; size_t last_plen; uint8_t last_guid[16];
    uint8_t peer[4];
    /* request log (for byte-exact comparison with docs/vectors) */
    uint8_t log[8][1100]; size_t log_len[8]; unsigned nlog;
    /* file upload reassembly */
    uint8_t file[8192]; size_t file_len; unsigned file_chunks, data_frames;
    int resume_at; unsigned resume_to; /* reply status 6 once when FILE_DATA idx==resume_at, asking for resume_to */
} fake_t;

/* independent minimal reply builder */
static size_t mk_reply(uint8_t *o, const uint8_t *guid, uint8_t cmd, uint8_t status,
                       uint32_t id, const uint8_t *pl, size_t n)
{
    size_t i, s = 0;
    o[0] = 'H'; o[1] = 'R'; memcpy(o + 2, guid, 16); o[18] = 0; o[19] = 28; o[20] = cmd; o[21] = status;
    o[22] = (uint8_t)(n >> 8); o[23] = (uint8_t)n;
    o[24] = (uint8_t)(id >> 24); o[25] = (uint8_t)(id >> 16); o[26] = (uint8_t)(id >> 8); o[27] = (uint8_t)id;
    if (n) memcpy(o + 28, pl, n);
    for (i = 0; i < 28 + n; i++) s += o[i];
    o[28 + n] = (uint8_t)(s >> 8); o[29 + n] = (uint8_t)s; o[30 + n] = 0xAA;
    return 31 + n;
}

static int f_send(void *ctx, const uint8_t *b, size_t len)
{
    fake_t *f = ctx;
    uint32_t id;
    uint8_t pl[256];
    size_t n = 0;
    f->sent++;
    if (f->nlog < 8 && len <= sizeof f->log[0]) { memcpy(f->log[f->nlog], b, len); f->log_len[f->nlog++] = len; }
    CHECK(len >= 30 && b[0] == 'H' && b[1] == 'T' && b[len - 1] == 0xAA);
    CHECK_EQ(((unsigned)b[4] << 8) | b[5], len);
    f->last_cmd = b[6];
    memcpy(f->last_guid, b + 7, 16);
    f->last_plen = len - 30;
    memcpy(f->last_payload, b + 27, f->last_plen < 64 ? f->last_plen : 64);
    id = ((uint32_t)b[23] << 24) | ((uint32_t)b[24] << 16) | ((uint32_t)b[25] << 8) | b[26];
    if (f->drop_next > 0) { f->drop_next--; f->out_len = 0; return (int)len; }
    if (b[6] == HD_CMD_GET_PARAMETERS) {
        /* masks: FF 0D EC A9 61 ...  reply with size 64x16 + model 145 + fw */
        size_t k = 0;
        unsigned hdr = ((unsigned)b[27] << 8) | b[28];
        memcpy(pl, b + 27, hdr);                       /* echo selector */
        k = hdr;
        if (b[29] & 1) { pl[k++] = 0; pl[k++] = 64; }  /* m1.b0 width  */
        if (b[29] & 2) { pl[k++] = 0; pl[k++] = 16; }  /* m1.b1 height */
        if (b[29] & 4) pl[k++] = 3;                    /* color mode */
        if (b[29] & 8) pl[k++] = 1;                    /* gray mode */
        if (b[29] & 0x10) pl[k++] = 0;
        if (b[29] & 0x20) pl[k++] = 0;
        if (b[29] & 0x40) pl[k++] = 0;
        if (b[29] & 0x80) pl[k++] = 0;
        n = k;                                          /* higher masks unused here */
        { size_t j; for (j = 1; j < hdr - 2; j++) pl[2 + j] = 0; }
    } else if (b[6] == HD_CMD_FILE_START) {
        f->file_chunks = ((unsigned)b[27 + 3] << 8) | b[27 + 4];
        f->file_len = 0; f->data_frames = 0;
        n = 0;
    } else if (b[6] == HD_CMD_FILE_DATA) {
        unsigned idx = ((unsigned)b[27 + 3] << 8) | b[27 + 4];
        f->data_frames++;
        if (f->resume_at == (int)idx) {
            f->resume_at = -1;
            pl[0] = (uint8_t)f->resume_to; pl[1] = (uint8_t)(f->resume_to >> 8);
            f->out_len = mk_reply(f->out, GUID, b[6], 6, id, pl, 2);
            return (int)len;
        }
        if (idx * 1000 + (len - 35) <= sizeof f->file) {
            memcpy(f->file + idx * 1000, b + 27 + 5, len - 35);
            if (idx * 1000 + (len - 35) > f->file_len) f->file_len = idx * 1000 + (len - 35);
        }
        n = 0;
    } else {
        n = 0;
    }
    f->out_len = mk_reply(f->out, GUID, b[6], 0, id, pl, n);
    if (f->status_times > 0) {
        f->status_times--;
        f->out_len = mk_reply(f->out, GUID, b[6], (uint8_t)f->status_next, id, NULL, 0);
    }
    if (f->corrupt_next > 0) { f->corrupt_next--; f->out[f->out_len - 2] ^= 0x01; }
    return (int)len;
}

static int f_recv(void *ctx, uint8_t *buf, size_t cap, uint32_t timeout, uint8_t src[4])
{
    fake_t *f = ctx;
    if (!f->out_len) { f->clock += timeout; return 0; }
    CHECK(f->out_len <= cap);
    memcpy(buf, f->out, f->out_len);
    if (src) { src[0] = 192; src[1] = 168; src[2] = 4; src[3] = 1; }
    { int n = (int)f->out_len; f->out_len = 0; return n; }
}
static int f_peer(void *ctx, const uint8_t ip[4]) { memcpy(((fake_t *)ctx)->peer, ip, 4); return 0; }
static uint32_t f_now(void *ctx) { return ((fake_t *)ctx)->clock; }


static fake_t F;
static uint8_t TX[1100], RX[1024];

static void setup(hd_client_t *c)
{
    hd_transport_t t;
    memset(&F, 0, sizeof F);
    F.resume_at = -1;
    t.ctx = &F; t.send = f_send; t.recv = f_recv; t.set_peer = f_peer; t.now_ms = f_now; t.sleep_ms = NULL;
    CHECK_EQ(hd_client_init(c, &t, TX, sizeof TX, RX, sizeof RX, 100), HD_OK);
    memcpy(c->guid, GUID, 16);
}
#endif
