/* Unit tests for hd_proto.c, driven by docs/vectors/frames.json. */
#include <stdlib.h>
#include "hd_test.h"
#include "huidu/hd_proto.h"
#include "vectors_gen.h"

static int hex2bin(const char *s, uint8_t *out, size_t cap)
{
    size_t n = 0;
    while (*s) {
        unsigned v;
        char b[3];
        if (*s == ' ') { s++; continue; }
        b[0] = s[0]; b[1] = s[1]; b[2] = 0;
        if (!s[1] || n >= cap) return -1;
        v = (unsigned)strtoul(b, NULL, 16);
        out[n++] = (uint8_t)v;
        s += 2;
    }
    return (int)n;
}

static const hd_vec_t *vec(const char *name)
{
    size_t i;
    for (i = 0; i < sizeof HD_VECS / sizeof HD_VECS[0]; i++)
        if (!strcmp(HD_VECS[i].name, name)) return &HD_VECS[i];
    printf("  missing vector %s\n", name);
    hd_t_fail++;
    return NULL;
}

/* Rebuild every vector's request from its decoded fields: must be identical. */
static void test_framing_all_vectors(void)
{
    size_t i;
    for (i = 0; i < sizeof HD_VECS / sizeof HD_VECS[0]; i++) {
        uint8_t req[512], out[512];
        int n = hex2bin(HD_VECS[i].request_hex, req, sizeof req), m;
        uint32_t id;
        const uint8_t *guid;
        static const uint8_t zero[16];
        printf("  vector %s\n", HD_VECS[i].name);
        CHECK(n > 30);
        if (n <= 30) continue;
        id = ((uint32_t)req[23] << 24) | ((uint32_t)req[24] << 16) | ((uint32_t)req[25] << 8) | req[26];
        guid = req + 7;
        if (memcmp(guid, zero, 16) == 0) guid = NULL;
        m = hd_build_request(out, sizeof out, req[6], guid, id, req + 27, (size_t)n - 30);
        CHECK_EQ(m, n);
        if (m == n) CHECK_MEM(out, req, (size_t)n);
        CHECK_EQ(hd_sum16(req, (size_t)n - 3), (req[n - 3] << 8) | req[n - 2]);
        if (HD_VECS[i].reply_hex[0]) {
            uint8_t rep[512];
            hd_reply_t r;
            int rn = hex2bin(HD_VECS[i].reply_hex, rep, sizeof rep);
            CHECK_EQ(hd_parse_reply(rep, (size_t)rn, &r), HD_OK);
            CHECK_EQ(r.cmd, req[6]);
            CHECK_EQ(r.msg_id, id);
            CHECK_EQ(r.status, 0);
            CHECK_EQ(r.frame_len, rn);
        }
    }
}

/* Payload builders must produce exactly the payload bytes inside the vectors. */
static void check_payload(const char *name, const uint8_t *pl, int len)
{
    const hd_vec_t *v = vec(name);
    uint8_t req[512];
    int n;
    if (!v) return;
    n = hex2bin(v->request_hex, req, sizeof req);
    CHECK_EQ(len, n - 30);
    if (len == n - 30) CHECK_MEM(pl, req + 27, (size_t)len);
}

static void test_payloads(void)
{
    uint8_t b[128];
    int n;
    n = hd_pl_get_params(b, sizeof b, HD_MASK_DISCOVERY, sizeof HD_MASK_DISCOVERY);
    check_payload("discover", b, n);
    n = hd_pl_get_params(b, sizeof b, HD_MASK_BRIGHTNESS, sizeof HD_MASK_BRIGHTNESS);
    check_payload("get_brightness", b, n);
    n = hd_pl_brightness(b, sizeof b, 50);  check_payload("set_brightness_50", b, n);
    n = hd_pl_brightness(b, sizeof b, 100); check_payload("set_brightness_100", b, n);
    n = hd_pl_time(b, sizeof b, vec("set_time")->local_epoch); check_payload("set_time", b, n);
    n = hd_pl_screen_power(b, sizeof b, 0); check_payload("screen_off", b, n);
    n = hd_pl_screen_power(b, sizeof b, 1); check_payload("screen_on", b, n);
    n = hd_pl_reboot(b, sizeof b, 1);       check_payload("reboot", b, n);
    n = hd_pl_screen_params(b, sizeof b, 32, 16, 100, 0); check_payload("set_screen_32x16_single", b, n);
    CHECK_EQ(hd_pl_brightness(b, 14, 50), HD_ERR_BUF);
}

static void test_helpers(void)
{
    unsigned p;
    CHECK_EQ(hd_civil_to_epoch(2026, 11, 29, 12, 0, 0), 1795953600u);
    CHECK_EQ(hd_civil_to_epoch(1970, 1, 1, 0, 0, 0), 0);
    CHECK_EQ(hd_civil_to_epoch(2000, 3, 1, 0, 0, 0), 951868800u);
    CHECK_EQ(hd_brightness_to_raw(50), 25);
    CHECK_EQ(hd_brightness_to_raw(100), 49);
    CHECK_EQ(hd_brightness_to_raw(0), 0);
    for (p = 0; p <= 100; p++) CHECK(hd_brightness_from_raw(hd_brightness_to_raw(p)) <= 100);
    {
        uint8_t g[16];
        hex2bin("10 ff 12 6e 14 15 16 7a 58 19 01 1b 1c 1d 00 01", g, 16);
        CHECK(hd_guid_valid(g));
        CHECK_EQ(hd_guid_model(g), 145);
        g[7] ^= 0x10;
        CHECK(!hd_guid_valid(g));
    }
}

static void test_reply_rejects(void)
{
    uint8_t rep[512], junk[600];
    hd_reply_t r;
    int n = hex2bin(vec("set_brightness_50")->reply_hex, rep, sizeof rep);
    CHECK_EQ(hd_parse_reply(rep, (size_t)n, &r), HD_OK);
    CHECK_EQ(hd_parse_reply(rep, (size_t)n - 1, &r), HD_ERR_PROTO);   /* truncated */
    rep[n - 1] = 0; CHECK_EQ(hd_parse_reply(rep, (size_t)n, &r), HD_ERR_PROTO); /* bad trailer */
    rep[n - 1] = 0xAA; rep[5] ^= 1; CHECK_EQ(hd_parse_reply(rep, (size_t)n, &r), HD_ERR_PROTO); /* bad sum */
    rep[5] ^= 1;
    /* leading garbage is skipped */
    memset(junk, 0x55, 7); memcpy(junk + 7, rep, (size_t)n);
    CHECK_EQ(hd_parse_reply(junk, (size_t)n + 7, &r), HD_OK);
    CHECK_EQ(hd_parse_reply(NULL, 0, &r), HD_ERR_ARG);
}

static void test_params(void)
{
    uint8_t rep[512];
    hd_reply_t r;
    hd_params_t p;
    int n = hex2bin(vec("get_brightness")->reply_hex, rep, sizeof rep);
    CHECK_EQ(hd_parse_reply(rep, (size_t)n, &r), HD_OK);
    CHECK_EQ(hd_parse_params(r.payload, r.payload_len, &p), HD_OK);
    CHECK(p.present & HD_P_BRIGHTNESS);
    CHECK_EQ(p.bright_mode, 0);
    CHECK_EQ(hd_brightness_from_raw(p.bright_raw), 51); /* app's read-back map: 50 -> raw 25 -> 51 */
    CHECK_EQ(hd_parse_params(r.payload, 1, &p), HD_ERR_PROTO);
    CHECK_EQ(hd_parse_params(r.payload, 12, &p), HD_ERR_PROTO); /* data truncated */
}

int main(void)
{
    test_framing_all_vectors();
    test_payloads();
    test_helpers();
    test_reply_rejects();
    test_params();
    HD_TEST_DONE();
}
