/* hd_client tests against an in-process fake card behind an hd_transport_t,
 * with fault injection (drops, bad checksum, busy/checksum-error status). */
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
static uint8_t TX[512], RX[1024];

static void setup(hd_client_t *c)
{
    hd_transport_t t;
    memset(&F, 0, sizeof F);
    t.ctx = &F; t.send = f_send; t.recv = f_recv; t.set_peer = f_peer; t.now_ms = f_now;
    CHECK_EQ(hd_client_init(c, &t, TX, sizeof TX, RX, sizeof RX, 100), HD_OK);
    memcpy(c->guid, GUID, 16);
}

int main(void)
{
    hd_client_t c;
    hd_device_t devs[4];
    hd_params_t p;

    printf("  init validation\n");
    {
        hd_transport_t t = {0};
        CHECK_EQ(hd_client_init(&c, &t, TX, sizeof TX, RX, sizeof RX, 0), HD_ERR_ARG);
        setup(&c);
        CHECK_EQ(hd_client_init(&c, &(hd_transport_t){&F, f_send, f_recv, f_peer, f_now}, TX, sizeof TX, RX, 100, 0), HD_ERR_BUF);
        setup(&c);
    }

    printf("  simple commands\n");
    CHECK_EQ(hd_set_brightness(&c, 50), HD_OK);
    CHECK_EQ(F.last_cmd, HD_CMD_SET_LUMINANCE);
    CHECK_EQ(F.last_plen, 15);
    CHECK_EQ(F.last_payload[3], 25);
    CHECK_MEM(F.last_guid, GUID, 16);
    CHECK_EQ(hd_screen_power(&c, 0), HD_OK);
    CHECK_EQ(F.last_cmd, HD_CMD_SET_SPECIFIED_PARAM);
    CHECK_EQ(F.last_payload[8], 1);
    CHECK_EQ(hd_set_time(&c, 1795953600u), HD_OK);
    CHECK_EQ(F.last_cmd, HD_CMD_SET_TIME);

    printf("  retry after dropped request\n");
    F.sent = 0; F.drop_next = 2;
    CHECK_EQ(hd_screen_power(&c, 1), HD_OK);
    CHECK_EQ(F.sent, 3);

    printf("  gives up after all retries\n");
    F.sent = 0; F.drop_next = 100;
    CHECK_EQ(hd_screen_power(&c, 1), HD_ERR_TIMEOUT);
    CHECK_EQ(F.sent, c.retries);

    printf("  bad checksum reply is ignored then retried\n");
    F.drop_next = 0; F.corrupt_next = 1;
    CHECK_EQ(hd_set_brightness(&c, 10), HD_OK);

    printf("  device checksum-error status triggers resend\n");
    F.sent = 0; F.status_next = HD_STATUS_CHECKSUM_ERROR; F.status_times = 1;
    CHECK_EQ(hd_set_brightness(&c, 10), HD_OK);
    CHECK_EQ(F.sent, 2);

    printf("  other device status is an error\n");
    F.status_next = 3; F.status_times = 1;
    CHECK_EQ(hd_set_brightness(&c, 10), HD_ERR_DEVICE);
    CHECK_EQ(c.last_status, 3);

    printf("  discovery + info\n");
    memset(c.guid, 0, 16);
    CHECK_EQ(hd_discover(&c, devs, 4, 500), 1);
    CHECK_MEM(devs[0].guid, GUID, 16);
    CHECK_EQ(devs[0].ip[3], 1);
    CHECK_EQ(F.last_cmd, HD_CMD_GET_PARAMETERS);
    CHECK(devs[0].params.present & HD_P_SIZE);
    CHECK_EQ(devs[0].params.width, 64);
    CHECK_EQ(devs[0].params.height, 16);
    CHECK_EQ(hd_client_select(&c, &devs[0]), HD_OK);
    CHECK_EQ(F.peer[2], 4);
    CHECK_MEM(c.guid, GUID, 16);
    CHECK_EQ(hd_get_info(&c, &p), HD_OK);
    CHECK_EQ(p.width, 64);

    HD_TEST_DONE();
}
