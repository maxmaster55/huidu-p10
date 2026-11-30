/* Text rendering, program-file builder and upload, checked against
 * docs/vectors/program_hi.json (byte-exact) using the in-process fake card. */
#include <stdlib.h>
#include "fake_card.h"
#include "huidu/hd_text.h"
#include "program_gen.h"

static int hex2bin(const char *s, uint8_t *out, size_t cap)
{
    size_t n = 0;
    while (*s) {
        char b[3];
        if (*s == ' ') { s++; continue; }
        b[0] = s[0]; b[1] = s[1]; b[2] = 0;
        if (!s[1] || n >= cap) return -1;
        out[n++] = (uint8_t)strtoul(b, NULL, 16);
        s += 2;
    }
    return (int)n;
}

static uint8_t SCREEN[512], BITMAP[128];

static void test_vector_program(void)
{
    uint8_t out[512];
    hd_program_t p;
    int n = hex2bin(HD_SCREEN_FILE_HEX, SCREEN, sizeof SCREEN);
    int bn = hex2bin(HD_PAGE_BITMAP_HEX, BITMAP, sizeof BITMAP);
    printf("  program_hi.json byte-exact\n");
    CHECK_EQ(n, 233);
    memset(&p, 0, sizeof p);
    p.w = 32; p.h = 16; p.effect = 0; p.speed = 10; p.hold_s = 3;
    memcpy(p.uuid, SCREEN + 31 + 34, 16);       /* program id is free: take the vector's */
    p.bitmap = BITMAP; p.bitmap_len = (size_t)bn; p.bitmap_w = 32;
    CHECK_EQ(hd_build_program(out, sizeof out, &p), n);
    CHECK_MEM(out, SCREEN, (size_t)n);
    CHECK_EQ(hd_build_program(out, 100, &p), HD_ERR_BUF);
}

static void test_upload_vector(void)
{
    hd_client_t c;
    uint8_t req[1100];
    int n;
    printf("  upload frames equal vector\n");
    setup(&c);
    c.msg_id = 0x0FFF;                      /* vector ids are 0x1000, 0x1001, 0x1002 */
    CHECK_EQ(hd_upload_file(&c, 48879, SCREEN, 233), HD_OK);
    CHECK_EQ(F.nlog, 3);
    n = hex2bin(HD_UP_START_HEX, req, sizeof req); CHECK_EQ(F.log_len[0], n); CHECK_MEM(F.log[0], req, (size_t)n);
    n = hex2bin(HD_UP_DATA0_HEX, req, sizeof req); CHECK_EQ(F.log_len[1], n); CHECK_MEM(F.log[1], req, (size_t)n);
    n = hex2bin(HD_UP_END_HEX, req, sizeof req);   CHECK_EQ(F.log_len[2], n); CHECK_MEM(F.log[2], req, (size_t)n);
}

static void test_upload_multichunk(void)
{
    hd_client_t c;
    static uint8_t data[2500];
    size_t i;
    printf("  multi-chunk upload and resume\n");
    for (i = 0; i < sizeof data; i++) data[i] = (uint8_t)(i * 7 + 1);
    setup(&c);
    CHECK_EQ(hd_upload_file(&c, 7, data, sizeof data), HD_OK);
    CHECK_EQ(F.file_chunks, 3);
    CHECK_EQ(F.file_len, sizeof data);
    CHECK_MEM(F.file, data, sizeof data);
    /* card asks to resume from chunk 0 when chunk 2 arrives */
    setup(&c);
    F.resume_at = 2; F.resume_to = 0;
    CHECK_EQ(hd_upload_file(&c, 7, data, sizeof data), HD_OK);
    CHECK_EQ(F.data_frames, 6);              /* 0,1,2(rejected),0,1,2 */
    CHECK_MEM(F.file, data, sizeof data);
    /* busy FILE_START is retried */
    setup(&c);
    F.status_next = HD_STATUS_SYSTEM_BUSY; F.status_times = 1;
    CHECK_EQ(hd_upload_file(&c, 7, data, 100), HD_OK);
    /* too-small tx buffer */
    setup(&c);
    c.tx_cap = 200;
    CHECK_EQ(hd_upload_file(&c, 7, data, 100), HD_ERR_BUF);
    CHECK_EQ(hd_upload_file(&c, 7, data, 0), HD_ERR_ARG);
}

static int px(const hd_canvas_t *c, int x, int y)
{
    return c->column_major ? (c->bits[(size_t)x * c->stride + (unsigned)y / 8] >> (7 - y % 8)) & 1
                           : (c->bits[(size_t)y * c->stride + (unsigned)x / 8] >> (7 - x % 8)) & 1;
}

static void test_canvas(void)
{
    uint8_t buf[64];
    hd_canvas_t c;
    int y;
    printf("  canvas / font\n");
    CHECK_EQ(hd_canvas_init(&c, buf, sizeof buf, 32, 16, 0), HD_OK);
    hd_canvas_text(&c, 0, 0, "H", 1);
    for (y = 0; y < 7; y++) CHECK_EQ(px(&c, 0, y), 1);      /* left stem */
    for (y = 0; y < 7; y++) CHECK_EQ(px(&c, 4, y), 1);      /* right stem */
    CHECK_EQ(px(&c, 2, 3), 1);                               /* crossbar */
    CHECK_EQ(px(&c, 2, 0), 0);
    /* scale 2 doubles the glyph, set outside bounds is ignored */
    hd_canvas_init(&c, buf, sizeof buf, 32, 16, 0);
    hd_canvas_text(&c, 0, 0, "H", 2);
    CHECK_EQ(px(&c, 1, 13), 1);
    CHECK_EQ(px(&c, 9, 0), 1);
    hd_canvas_set(&c, -1, -1); hd_canvas_set(&c, 99, 99);
    CHECK_EQ(hd_text_width("HI", 1), 11);
    CHECK_EQ(hd_text_width("", 3), 0);
    CHECK_EQ(hd_canvas_init(&c, buf, 10, 32, 16, 0), HD_ERR_BUF);
    CHECK_EQ(hd_canvas_init(&c, buf, sizeof buf, 30, 16, 0), HD_ERR_ARG);
    /* every printable ASCII glyph has some lit pixel except space */
    { int ch; for (ch = 0x21; ch < 0x7F; ch++) { int k, any = 0; const uint8_t *g = hd_font5x7_glyph((char)ch);
        for (k = 0; k < 5; k++) any |= g[k]; CHECK(any); } }
}

static void test_build_text(void)
{
    uint8_t out[1024];
    hd_text_opts_t o;
    int n;
    printf("  hd_text_build_file\n");
    hd_text_opts_default(&o, 32, 16);
    n = hd_text_build_file(out, sizeof out, &o, "HI");
    CHECK_EQ(n, 233);                     /* 169 + 32x16/8 */
    CHECK(out[0] == 'H' && out[1] == 'C' && out[31] == 'H' && out[32] == 'P');
    CHECK_EQ(out[140 + 22], HD_FX_STATIC); /* item effect byte (item at 31+68+41 = 140) */
    {   /* rendered 'H' stem sits in the page bitmap, vertically centred: scale 2 => rows 1..14 */
        const uint8_t *bm = out + HD_FILE_OVERHEAD;
        CHECK(bm[1 * 4] != 0);
        CHECK_EQ(bm[0], 0);
    }
    /* long text on a 32px screen -> marquee, column-major */
    n = hd_text_build_file(out, sizeof out, &o, "HELLO WORLD");
    CHECK(n > 0);
    CHECK_EQ(out[140 + 22], HD_FX_MARQUEE_LEFT);
    CHECK_EQ(n, (int)(HD_FILE_OVERHEAD + 4u * (hd_text_width("HELLO WORLD", 2) + 1)));
    /* too small buffers / bad args */
    CHECK_EQ(hd_text_build_file(out, 100, &o, "HI"), HD_ERR_BUF);
    CHECK_EQ(hd_text_build_file(out, 200, &o, "HI"), HD_ERR_BUF);
    o.x = 20; o.w = 20;
    CHECK_EQ(hd_text_build_file(out, sizeof out, &o, "HI"), HD_ERR_ARG);
    /* area at x=20: page width is round32(w + x%32) */
    hd_text_opts_default(&o, 64, 16); o.x = 40; o.w = 24;
    n = hd_text_build_file(out, sizeof out, &o, "A");
    CHECK_EQ(n, (int)(HD_FILE_OVERHEAD + 16u * 32 / 8));

    /* hold_s = 0 encoded directly, blank static frame sets content = bitmap_w, marquee keeps full bitmap_w */
    {
        uint8_t bm[256];
        hd_program_t p;
        memset(bm, 0, sizeof bm);
        memset(&p, 0, sizeof p);
        p.w = 32; p.h = 16; p.effect = HD_FX_STATIC; p.speed = 10; p.hold_s = 0;
        p.bitmap = bm; p.bitmap_w = 32; p.bitmap_len = 64; p.column_major = 0;
        n = hd_build_program(out, sizeof out, &p);
        CHECK_EQ(n, (int)(HD_FILE_OVERHEAD + 64u));
        CHECK_EQ(out[140 + 26], 0);
        CHECK_EQ(((unsigned)out[140 + 20] << 8) | out[140 + 21], 32u);

        /* column-major marquee with 1 lit column + trailing blank columns keeps full bitmap_w */
        bm[0] = 0xFF;
        p.effect = HD_FX_MARQUEE_LEFT; p.column_major = 1; p.bitmap_w = 64; p.bitmap_len = 256;
        n = hd_build_program(out, sizeof out, &p);
        CHECK_EQ(n, (int)(HD_FILE_OVERHEAD + 256u));
        CHECK_EQ(out[140 + 26], 0);
        CHECK_EQ(((unsigned)out[140 + 20] << 8) | out[140 + 21], 64u);
    }
}

static void test_send_text(void)
{
    hd_client_t c;
    hd_text_opts_t o;
    static uint8_t work[1024];
    printf("  hd_send_text end to end (fake card)\n");
    setup(&c);
    hd_text_opts_default(&o, 32, 16);
    CHECK_EQ(hd_send_text(&c, &o, "HI", work, sizeof work), HD_OK);
    CHECK_EQ(F.file_len, 233);
    CHECK_MEM(F.file, work, 233);
    CHECK_EQ(F.nlog, 3);
    CHECK_EQ(hd_set_screen_size(&c, 32, 16, 100), HD_OK);
    CHECK_EQ(F.last_cmd, HD_CMD_SET_SCREEN_PARAMETER);
    CHECK_EQ(F.last_plen, 66);
}

int main(void)
{
    test_vector_program();
    test_upload_vector();
    test_upload_multichunk();
    test_canvas();
    test_build_text();
    test_send_text();
    HD_TEST_DONE();
}
