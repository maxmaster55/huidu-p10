#include "huidu/hd_proto.h"

#include <string.h>

const uint8_t HD_MASK_DISCOVERY[10] = {0xFF, 0x0D, 0xEC, 0xA9, 0x61, 0x00, 0x00, 0xC6, 0x00, 0x01};
const uint8_t HD_MASK_BRIGHTNESS[7] = {0x00, 0x00, 0x40, 0x00, 0x00, 0x00, 0x00};
const uint8_t HD_MASK_SCREEN[7] = {0xFF, 0x0F, 0x00, 0x00, 0xF1, 0x02, 0x00};

static void put16(uint8_t *p, unsigned v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}
static unsigned get16(const uint8_t *p) { return ((unsigned)p[0] << 8) | p[1]; }
static uint32_t get32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

uint16_t hd_sum16(const uint8_t *p, size_t len)
{
    uint32_t s = 0;
    size_t i;
    for (i = 0; i < len; i++) s += p[i];
    return (uint16_t)(s & 0xFFFFu);
}

int hd_build_request(uint8_t *out, size_t cap, uint8_t cmd, const uint8_t *guid,
                     uint32_t msg_id, const uint8_t *payload, size_t payload_len)
{
    return hd_build_request2(out, cap, cmd, guid, msg_id, payload, payload_len, NULL, 0);
}

int hd_build_request2(uint8_t *out, size_t cap, uint8_t cmd, const uint8_t *guid, uint32_t msg_id,
                      const uint8_t *p1, size_t n1, const uint8_t *p2, size_t n2)
{
    size_t payload_len = n1 + n2;
    size_t total = payload_len + HD_REQ_OVERHEAD;
    if (!out || (n1 && !p1) || (n2 && !p2) || total > 0xFFFFu) return HD_ERR_ARG;
    if (cap < total) return HD_ERR_BUF;
    out[0] = 'H'; out[1] = 'T';
    put16(out + 2, 27);
    put16(out + 4, (unsigned)total);
    out[6] = cmd;
    if (guid) memcpy(out + 7, guid, HD_GUID_LEN); else memset(out + 7, 0, HD_GUID_LEN);
    put32(out + 23, msg_id);
    if (n1) memcpy(out + 27, p1, n1);
    if (n2) memcpy(out + 27 + n1, p2, n2);
    put16(out + 27 + payload_len, hd_sum16(out, 27 + payload_len));
    out[29 + payload_len] = 0xAA;
    return (int)total;
}

int hd_parse_reply(const uint8_t *buf, size_t len, hd_reply_t *out)
{
    size_t off;
    if (!buf || !out) return HD_ERR_ARG;
    for (off = 0; off + HD_REPLY_OVERHEAD <= len; off++) {
        const uint8_t *f = buf + off;
        size_t n, total;
        if (f[0] != 'H' || f[1] != 'R' || get16(f + 18) != 28) continue;
        n = get16(f + 22);
        total = n + HD_REPLY_OVERHEAD;
        if (off + total > len || f[total - 1] != 0xAA) continue;
        if (hd_sum16(f, 28 + n) != get16(f + 28 + n)) continue;
        memcpy(out->guid, f + 2, HD_GUID_LEN);
        out->cmd = f[20];
        out->status = f[21];
        out->msg_id = get32(f + 24);
        out->payload = f + 28;
        out->payload_len = (uint16_t)n;
        out->frame_len = total;
        return HD_OK;
    }
    return HD_ERR_PROTO;
}

int hd_guid_valid(const uint8_t g[HD_GUID_LEN])
{
    unsigned w = (unsigned)g[6] | ((unsigned)g[7] << 8);
    unsigned k = ((w >> 12) & 15u) ^ 13u;
    if ((((w >> 8) & 15u) ^ k) != 0) return 0;
    return ((((~k) << 4) & 0xE0u) ^ ((unsigned)g[8] & 0xE0u)) == 0;
}

uint16_t hd_guid_model(const uint8_t g[HD_GUID_LEN])
{
    return (uint16_t)~(((unsigned)g[1] << 8) | g[3]);
}

int hd_pl_get_params(uint8_t *out, size_t cap, const uint8_t *masks, size_t n)
{
    if (!out || !masks) return HD_ERR_ARG;
    if (cap < n + 2) return HD_ERR_BUF;
    put16(out, (unsigned)(n + 2));
    memcpy(out + 2, masks, n);
    return (int)(n + 2);
}

uint8_t hd_brightness_to_raw(unsigned p)
{
    unsigned v = p <= 48 ? p : p <= 51 ? 50 : p <= 97 ? p - 1 : 98;
    return (uint8_t)(v / 2);
}

unsigned hd_brightness_from_raw(unsigned raw)
{
    unsigned v = raw * 2;
    return v <= 48 ? v : v <= 51 ? 51 : v <= 97 ? v + 1 : 100;
}

int hd_pl_brightness(uint8_t *out, size_t cap, unsigned percent)
{
    if (!out) return HD_ERR_ARG;
    if (cap < 15) return HD_ERR_BUF;
    if (percent > 100) percent = 100;
    memset(out, 0, 15);
    out[0] = 15;
    out[3] = hd_brightness_to_raw(percent);
    out[4] = 49; /* unused slots are clamped to max, as the app does */
    out[5] = 49;
    return 15;
}

int hd_pl_time(uint8_t *out, size_t cap, uint32_t local_epoch)
{
    if (!out) return HD_ERR_ARG;
    if (cap < 14) return HD_ERR_BUF;
    memset(out, 0, 14);
    out[0] = 14;
    put32(out + 1, local_epoch);
    return 14;
}

uint32_t hd_civil_to_epoch(unsigned y, unsigned m, unsigned d, unsigned hh, unsigned mm, unsigned ss)
{
    /* days-from-civil (H. Hinnant), valid for y >= 1970 */
    long yy = (long)y - (m <= 2 ? 1 : 0);
    long era = yy / 400;
    long yoe = yy - era * 400;
    long doy = (153L * (long)(m > 2 ? m - 3 : m + 9) + 2) / 5 + (long)d - 1;
    long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    long days = era * 146097 + doe - 719468;
    return (uint32_t)((uint32_t)days * 86400u + hh * 3600u + mm * 60u + ss);
}

int hd_pl_screen_power(uint8_t *out, size_t cap, int on)
{
    static const uint8_t t[9] = {0x08, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00};
    if (!out) return HD_ERR_ARG;
    if (cap < sizeof t) return HD_ERR_BUF;
    memcpy(out, t, sizeof t);
    out[8] = on ? 0 : 1;
    return (int)sizeof t;
}

int hd_pl_screen_params(uint8_t *out, size_t cap, uint16_t width, uint16_t height,
                        unsigned brightness_percent, uint8_t color_mode)
{
    /* LedArt fallback cross-screen layout (x.d()), see docs/PROTOCOL.md 6.1 */
    static const uint8_t cross[24] = {0, 4, 0, 0, 0, 8, 0, 8, 0, 0, 0, 8, 0, 16, 0, 8,
                                      0, 4, 0, 16, 0, 8, 0, 8};
    uint8_t lum[15];
    if (!out) return HD_ERR_ARG;
    if (cap < 66) return HD_ERR_BUF;
    hd_pl_brightness(lum, sizeof lum, brightness_percent);
    memset(out, 0, 66);
    out[0] = 'H'; out[1] = 'S'; put16(out + 2, 66);
    put16(out + 4, width); put16(out + 6, height);
    memcpy(out + 19, lum + 1, 14);
    memcpy(out + 35, cross, sizeof cross);
    out[59] = color_mode;
    out[60] = 1; /* grey mode: 1 bit */
    return 66;
}

int hd_pl_file_start(uint8_t *out, size_t cap, uint16_t file_id, uint16_t chunks)
{
    if (!out) return HD_ERR_ARG;
    if (cap < 5) return HD_ERR_BUF;
    out[0] = 5; put16(out + 1, file_id); put16(out + 3, chunks);
    return 5;
}

int hd_pl_file_data_hdr(uint8_t *out, size_t cap, uint16_t file_id, uint16_t index)
{
    if (!out) return HD_ERR_ARG;
    if (cap < 5) return HD_ERR_BUF;
    out[0] = 5; put16(out + 1, file_id); put16(out + 3, index);
    return 5;
}

int hd_pl_file_end(uint8_t *out, size_t cap, uint16_t file_id)
{
    if (!out) return HD_ERR_ARG;
    if (cap < 3) return HD_ERR_BUF;
    out[0] = 3; put16(out + 1, file_id);
    return 3;
}

int hd_pl_reboot(uint8_t *out, size_t cap, uint8_t type)
{
    if (!out) return HD_ERR_ARG;
    if (cap < 2) return HD_ERR_BUF;
    out[0] = 2; out[1] = type;
    return 2;
}

/* ---- GET_PARAMETERS reply decoding ------------------------------------ */

typedef struct { const uint8_t *p; size_t left; } cursor_t;

static const uint8_t *take(cursor_t *c, size_t n)
{
    const uint8_t *r;
    if (c->left < n) return NULL;
    r = c->p; c->p += n; c->left -= n;
    return r;
}

static void copy_str(char *dst, size_t dst_cap, const uint8_t *src, size_t n)
{
    size_t i;
    for (i = 0; i < n && i + 1 < dst_cap && src[i]; i++) dst[i] = (char)src[i];
    dst[i] = 0;
}

/* Field sizes per mask byte (index 0..4 = m1..m5), bit 0..7; 0 = unknown. */
static const uint8_t FIELD_SIZE[5][8] = {
    {2, 2, 1, 1, 1, 1, 1, 1},
    {1, 1, 1, 1, 4, 24, 4, 4},
    {4, 16, 72, 24, 8, 7, 14, 4},
    {2, 2, 2, 1, 4, 32, 4, 0},
    {1, 1, 2, 2, 1, 2, 2, 4}
};

int hd_parse_params(const uint8_t *payload, size_t len, hd_params_t *o)
{
    cursor_t c;
    unsigned hdr, nmask, i, bit;
    const uint8_t *masks, *d;
    if (!payload || !o) return HD_ERR_ARG;
    memset(o, 0, sizeof *o);
    if (len < 2) return HD_ERR_PROTO;
    hdr = get16(payload);
    if (hdr < 2 || hdr > len) return HD_ERR_PROTO;
    nmask = hdr - 2;
    masks = payload + 2;
    c.p = payload + hdr; c.left = len - hdr;
    for (i = 0; i < 5 && i < nmask; i++) {
        for (bit = 0; bit < 8; bit++) {
            size_t sz = FIELD_SIZE[i][bit];
            if (!(masks[i] & (1u << bit))) continue;
            if (sz == 0) return HD_OK; /* unknown layout: stop here */
            d = take(&c, sz);
            if (!d) return HD_ERR_PROTO;
            switch (i * 8 + bit) {
            case 0: o->width = (uint16_t)get16(d); o->present |= HD_P_SIZE; break;
            case 1: o->height = (uint16_t)get16(d); break;
            case 2: o->color_mode = d[0]; o->present |= HD_P_COLOR; break;
            case 3: o->gray_mode = d[0]; break;
            case 8 + 5:
                memcpy(o->ip, d + 4, 4); memcpy(o->netmask, d + 8, 4);
                memcpy(o->gateway, d + 12, 4); memcpy(o->mac, d + 16, 6);
                o->present |= HD_P_NET; break;
            case 16 + 1: copy_str(o->card_id, sizeof o->card_id, d, 16); o->present |= HD_P_CARD_ID; break;
            case 16 + 2: copy_str(o->name, sizeof o->name, d, 72); o->present |= HD_P_NAME; break;
            case 16 + 6: o->bright_mode = d[0]; o->bright_raw = d[2]; o->present |= HD_P_BRIGHTNESS; break;
            case 24 + 0: o->model = (uint16_t)get16(d); o->present |= HD_P_MODEL; break;
            case 24 + 1: o->program_count = (uint16_t)get16(d); o->present |= HD_P_PROGRAMS; break;
            case 24 + 2: o->current_program = (uint16_t)get16(d); break;
            case 24 + 3: o->device_status = d[0]; o->present |= HD_P_STATUS; break;
            case 24 + 5: copy_str(o->firmware, sizeof o->firmware, d, 32); o->present |= HD_P_FIRMWARE; break;
            default: break;
            }
        }
    }
    return HD_OK;
}
