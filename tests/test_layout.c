/* Layout layer: validation, rendering fixed/scroll/live segments to program
 * bytes (checked with an independent parser and against hd_text_build_file),
 * value formatting, and push behaviour against the in-process fake card. */
#include "fake_card.h"
#include "huidu/hd_layout.h"

static uint8_t WORK[4096];

/* ---- independent program parser (offsets from docs/PROTOCOL.md 7.2-7.5) ---- */
typedef struct {
    unsigned x, y, w, h, effect, play, content, speed, hold;
    const uint8_t *bm; size_t bm_len;
} parsed_area_t;

static unsigned be16(const uint8_t *p) { return ((unsigned)p[0] << 8) | p[1]; }
static unsigned long be32(const uint8_t *p) { return ((unsigned long)be16(p) << 16) | be16(p + 2); }

static int parse(const uint8_t *f, size_t len, parsed_area_t *a, int max)
{
    unsigned long po;
    const uint8_t *hp;
    int n, i;
    if (len < 31 || f[0] != 'H' || f[1] != 'C' || f[2] != 27 || be16(f + 3) != 1) return -1;
    po = be32(f + 27);
    hp = f + po;
    if (hp[0] != 'H' || hp[1] != 'P' || be16(hp + 2) != 59 || hp[59] != 0) return -2;
    n = hp[4];
    if (n > max) return -3;
    for (i = 0; i < n; i++) {
        const uint8_t *ha = hp + be32(hp + 60 + 4 * i), *it;
        unsigned long full;
        if (be32(hp + 60 + 4 * n + 4 * i) != 0xFFFFFFFFul) return -4;
        if (ha[0] != 'H' || ha[1] != 'A' || be16(ha + 2) != 37 || be16(ha + 12) != 1) return -5;
        a[i].x = be16(ha + 4); a[i].y = be16(ha + 6); a[i].w = be16(ha + 8); a[i].h = be16(ha + 10);
        it = ha + be32(ha + 37);
        if (be16(it) != 22 || it[2] != 0x30 || be16(it + 3) != 1) return -6;
        full = be32(it + 15);
        if (full != 29) return -7;
        a[i].play = be16(it + 5);
        a[i].bm_len = be32(it + 11);
        a[i].content = be16(it + 20);
        a[i].effect = it[22]; a[i].speed = be16(it + 24); a[i].hold = it[26];
        a[i].bm = it + full;
        if ((size_t)(a[i].bm - f) + a[i].bm_len > len) return -8;
        if (i == n - 1 && (size_t)(a[i].bm - f) + a[i].bm_len != len) return -9;   /* no trailing garbage */
    }
    return n;
}

static int bit(const uint8_t *bm, unsigned stride, unsigned x, unsigned y) { return (bm[y * stride + x / 8] >> (7 - x % 8)) & 1; }
static int cbit(const uint8_t *bm, unsigned stride, unsigned x, unsigned y) { return (bm[x * stride + y / 8] >> (7 - y % 8)) & 1; }

static int lit_cols(const uint8_t *bm, unsigned stride, unsigned w, unsigned h, int *first, int *last)
{
    unsigned x, y;
    *first = -1; *last = -1;
    for (x = 0; x < w; x++)
        for (y = 0; y < h; y++)
            if (bit(bm, stride, x, y)) { if (*first < 0) *first = (int)x; *last = (int)x; }
    return *last >= 0;
}

/* ---- validation -------------------------------------------------------------- */

static void test_validate(void)
{
    hd_layout_t l;
    hd_segment_t s[3];
    char buf[16];
    printf("  validation\n");
    s[0] = hd_seg_fixed(0, 0, 64, 8, "A");
    CHECK_EQ(hd_layout_init(&l, 64, 16, s, 1, WORK, sizeof WORK), HD_OK);
    CHECK_EQ(hd_layout_init(&l, 64, 16, s, 0, WORK, sizeof WORK), HD_ERR_ARG);
    CHECK_EQ(hd_layout_init(&l, 64, 16, s, 9, WORK, sizeof WORK), HD_ERR_ARG);
    CHECK_EQ(hd_layout_init(&l, 0, 16, s, 1, WORK, sizeof WORK), HD_ERR_ARG);
    s[0] = hd_seg_fixed(40, 0, 32, 8, "A");                       /* sticks out of 64 */
    CHECK_EQ(hd_layout_init(&l, 64, 16, s, 1, WORK, sizeof WORK), HD_ERR_ARG);
    CHECK_EQ(l.err_seg, 0);
    s[0] = hd_seg_fixed(0, 0, 64, 8, "A"); s[1] = hd_seg_fixed(32, 4, 32, 8, "B");   /* overlap */
    CHECK_EQ(hd_layout_init(&l, 64, 16, s, 2, WORK, sizeof WORK), HD_ERR_ARG);
    CHECK_EQ(l.err_seg, 1);
    s[1] = hd_seg_fixed(0, 8, 64, 8, "B");                          /* touching is fine */
    CHECK_EQ(hd_layout_init(&l, 64, 16, s, 2, WORK, sizeof WORK), HD_OK);
    s[1] = hd_seg_live(0, 8, 64, 8, "no slot", buf, sizeof buf);
    CHECK_EQ(hd_layout_init(&l, 64, 16, s, 2, WORK, sizeof WORK), HD_ERR_ARG);
    s[1] = hd_seg_live(0, 8, 64, 8, "T {}", NULL, 0);                /* no buffer */
    CHECK_EQ(hd_layout_init(&l, 64, 16, s, 2, WORK, sizeof WORK), HD_ERR_ARG);
    s[1] = hd_seg_fixed(0, 8, 8, 8, "TOO WIDE");                    /* does not fit: use SCROLL */
    CHECK_EQ(hd_layout_init(&l, 64, 16, s, 2, WORK, sizeof WORK), HD_ERR_ARG);
    s[1] = hd_seg_scroll(0, 8, 8, 8, "TOO WIDE");
    CHECK_EQ(hd_layout_init(&l, 64, 16, s, 2, WORK, sizeof WORK), HD_OK);
    s[1] = hd_seg_fixed(0, 8, 64, 6, "A");                          /* 6 px < 7 px font */
    CHECK_EQ(hd_layout_init(&l, 64, 16, s, 2, WORK, sizeof WORK), HD_ERR_ARG);
    s[1] = hd_seg_fixed(0, 8, 64, 8, "A"); s[1].scale = 2;           /* 14 px font in 8 px */
    CHECK_EQ(hd_layout_init(&l, 64, 16, s, 2, WORK, sizeof WORK), HD_ERR_ARG);
    s[1] = hd_seg_fixed(0, 8, 64, 8, "A"); s[1].effect = HD_FX_MARQUEE_LEFT;
    CHECK_EQ(hd_layout_init(&l, 64, 16, s, 2, WORK, sizeof WORK), HD_ERR_ARG);
    s[1] = hd_seg_fixed(0, 8, 64, 8, NULL);
    CHECK_EQ(hd_layout_init(&l, 64, 16, s, 2, WORK, sizeof WORK), HD_ERR_ARG);
    /* output buffer too small is reported by render, not by validate */
    s[1] = hd_seg_fixed(0, 8, 64, 8, "B");
    CHECK_EQ(hd_layout_init(&l, 64, 16, s, 2, WORK, sizeof WORK), HD_OK);
    CHECK_EQ(hd_layout_render(&l, WORK, 100), HD_ERR_BUF);
}

/* ---- rendering ------------------------------------------------------------------- */

static void test_render_matches_text_api(void)
{
    hd_layout_t l;
    hd_segment_t s[1];
    uint8_t ref[1024];
    int n, rn;
    hd_text_opts_t o;
    printf("  single segment == hd_text_build_file (byte-exact)\n");
    s[0] = hd_seg_fixed(0, 0, 32, 16, "HI");
    s[0].align = HD_ALIGN_CENTER; s[0].speed = 10;
    CHECK_EQ(hd_layout_init(&l, 32, 16, s, 1, WORK, sizeof WORK), HD_OK);
    n = hd_layout_render(&l, WORK, sizeof WORK);
    hd_text_opts_default(&o, 32, 16);
    rn = hd_text_build_file(ref, sizeof ref, &o, "HI");
    CHECK_EQ(n, 233); CHECK_EQ(rn, 233);
    CHECK_MEM(WORK, ref, 233);
    /* marquee */
    s[0] = hd_seg_scroll(0, 0, 32, 16, "HELLO WORLD"); s[0].speed = 10;
    CHECK_EQ(hd_layout_init(&l, 32, 16, s, 1, WORK, sizeof WORK), HD_OK);
    n = hd_layout_render(&l, WORK, sizeof WORK);
    rn = hd_text_build_file(ref, sizeof ref, &o, "HELLO WORLD");
    CHECK(n > 0); CHECK_EQ(n, rn);
    CHECK_MEM(WORK, ref, (size_t)rn);
    /* x offset inside a 64 px chain: page shifted by x % 32 */
    s[0] = hd_seg_fixed(40, 0, 24, 16, "A"); s[0].align = HD_ALIGN_CENTER; s[0].speed = 10;
    CHECK_EQ(hd_layout_init(&l, 64, 16, s, 1, WORK, sizeof WORK), HD_OK);
    n = hd_layout_render(&l, WORK, sizeof WORK);
    hd_text_opts_default(&o, 64, 16); o.x = 40; o.w = 24;
    rn = hd_text_build_file(ref, sizeof ref, &o, "A");
    CHECK(n > 0); CHECK_EQ(n, rn);
    CHECK_MEM(WORK, ref, (size_t)rn);
}

static char LIVEBUF[24];

static void test_render_multi_area(void)
{
    hd_layout_t l;
    hd_segment_t s[3];
    parsed_area_t a[4];
    int n, f, la;
    unsigned total_expect;
    printf("  3-area screen (fixed + scroll + live) to program bytes\n");
    s[0] = hd_seg_fixed(0, 0, 64, 8, "TITLE");
    s[0].align = HD_ALIGN_CENTER; s[0].blink = 1;
    s[1] = hd_seg_scroll(0, 8, 32, 8, "A LONG MESSAGE");
    s[1].speed = 6; s[1].loops = 2; s[1].hold_s = 5;
    s[2] = hd_seg_live(32, 8, 32, 8, "T={}C", LIVEBUF, sizeof LIVEBUF);
    s[2].align = HD_ALIGN_RIGHT; s[2].vwidth = 2;
    CHECK_EQ(hd_layout_init(&l, 64, 16, s, 3, WORK, sizeof WORK), HD_OK);
    CHECK_EQ(hd_layout_set_int(&l, &s[2], 7), 1);
    CHECK(!strcmp(LIVEBUF, "T= 7C"));
    n = hd_layout_render(&l, WORK, sizeof WORK);
    /* title page 64x8: 64 B; scroll: 4 B/col (h 8 -> 32 rows) * (14*6-1+1); live page 32x8: 32 B */
    total_expect = 31 + 60 + 24 + 3 * 70 + 64 + 4 * (14 * 6) + 32;
    CHECK_EQ(n, (int)total_expect);
    CHECK_EQ(parse(WORK, (size_t)n, a, 4), 3);
    /* area 0 */
    CHECK(a[0].x == 0 && a[0].y == 0 && a[0].w == 64 && a[0].h == 8);
    CHECK_EQ(a[0].effect, 34); CHECK_EQ(a[0].play, 1); CHECK_EQ(a[0].bm_len, 64);
    CHECK(lit_cols(a[0].bm, 8, 64, 8, &f, &la));
    CHECK_EQ(a[0].content, la);
    CHECK(f + la == 62 || f + la == 63);                    /* centred: margins equal within 1 px */
    /* area 1: marquee */
    CHECK(a[1].x == 0 && a[1].y == 8 && a[1].w == 32 && a[1].h == 8);
    CHECK_EQ(a[1].effect, 202); CHECK_EQ(a[1].play, 2); CHECK_EQ(a[1].speed, 6); CHECK_EQ(a[1].hold, 5);
    CHECK_EQ(a[1].bm_len, 4 * (14 * 6));
    CHECK(cbit(a[1].bm, 4, 0, 0) == 0);
    {   /* 'A' is the first glyph: col 1 of 'A' (0x7C) has pixels in rows 1..6 (font scale 1, row 0 of area) */
        unsigned y, any = 0;
        for (y = 0; y < 8; y++) any |= (unsigned)cbit(a[1].bm, 4, 2, y);
        CHECK(any);
    }
    /* area 2: live, right aligned: last lit column == w-1 ('C' ends at the edge) */
    CHECK(a[2].x == 32 && a[2].y == 8 && a[2].w == 32 && a[2].h == 8);
    CHECK_EQ(a[2].effect, 0); CHECK_EQ(a[2].bm_len, 32);
    CHECK(lit_cols(a[2].bm, 4, 32, 8, &f, &la));
    CHECK_EQ(la, 31);
    /* the same text drawn independently lands on identical pixels */
    {
        uint8_t bits[32];
        hd_canvas_t cv;
        hd_canvas_init(&cv, bits, sizeof bits, 32, 8, 0);
        hd_canvas_text(&cv, 32 - (int)hd_text_width("T= 7C", 1), 0, "T= 7C", 1);
        CHECK_MEM(a[2].bm, bits, 32);
    }
    /* scroll right + effect codes + hold_s=0 + scroll_pad preserved in content */
    s[1].scroll_right = 1;
    s[1].hold_s = 0;
    s[1].scroll_pad = 24;
    n = hd_layout_render(&l, WORK, sizeof WORK);
    CHECK_EQ(parse(WORK, (size_t)n, a, 4), 3);
    CHECK_EQ(a[1].effect, 203);
    CHECK_EQ(a[1].hold, 0);
    CHECK_EQ(a[1].content, a[1].bm_len / 4);
    /* empty static segment sets content = bm_w instead of 0 */
    {
        hd_layout_t bl;
        hd_segment_t bs = hd_seg_fixed(0, 0, 32, 16, " "); bs.hold_s = 0;
        parsed_area_t ba[1];
        CHECK_EQ(hd_layout_init(&bl, 32, 16, &bs, 1, WORK, sizeof WORK), HD_OK);
        CHECK_EQ(parse(WORK, (size_t)hd_layout_render(&bl, WORK, sizeof WORK), ba, 1), 1);
        CHECK_EQ(ba[0].hold, 0);
        CHECK_EQ(ba[0].content, 32u);
    }
    /* work buffer exactly the file size is enough */
    CHECK_EQ(hd_layout_render(&l, WORK, (size_t)n), n);
    CHECK_EQ(hd_layout_render(&l, WORK, (size_t)n - 1), HD_ERR_BUF);
}

static void test_alignment_and_rtl(void)
{
    hd_layout_t l;
    hd_segment_t s[1];
    parsed_area_t a[1];
    int n, f, la;
    printf("  alignment, auto RTL, auto scale\n");
    s[0] = hd_seg_fixed(0, 0, 32, 8, "HI");
    s[0].align = HD_ALIGN_LEFT;
    hd_layout_init(&l, 32, 16, s, 1, WORK, sizeof WORK);
    n = hd_layout_render(&l, WORK, sizeof WORK); CHECK_EQ(parse(WORK, (size_t)n, a, 1), 1);
    lit_cols(a[0].bm, 4, 32, 8, &f, &la); CHECK_EQ(f, 0);
    s[0].align = HD_ALIGN_RIGHT;
    n = hd_layout_render(&l, WORK, sizeof WORK); parse(WORK, (size_t)n, a, 1);
    lit_cols(a[0].bm, 4, 32, 8, &f, &la); CHECK_EQ(la, 30);
    s[0].align = HD_ALIGN_START;                            /* LTR text: start == left */
    n = hd_layout_render(&l, WORK, sizeof WORK); parse(WORK, (size_t)n, a, 1);
    lit_cols(a[0].bm, 4, 32, 8, &f, &la); CHECK_EQ(f, 0);
    /* Arabic text (U+0633 U+0644 U+0627 U+0645): AUTO direction -> RTL -> START means right */
    s[0] = hd_seg_fixed(0, 0, 32, 8, "\xD8\xB3\xD9\x84\xD8\xA7\xD9\x85");
    hd_layout_init(&l, 32, 16, s, 1, WORK, sizeof WORK);
    n = hd_layout_render(&l, WORK, sizeof WORK); CHECK_EQ(parse(WORK, (size_t)n, a, 1), 1);
    lit_cols(a[0].bm, 4, 32, 8, &f, &la); CHECK(la >= 29);   /* '?' stub glyph has a blank last column */
    s[0].dir = HD_DIR_LTR;                                  /* forced LTR: left */
    n = hd_layout_render(&l, WORK, sizeof WORK); parse(WORK, (size_t)n, a, 1);
    lit_cols(a[0].bm, 4, 32, 8, &f, &la); CHECK_EQ(f, 0);
    /* auto scale: 16 px area picks 2x when it fits, 1x when it does not */
    s[0] = hd_seg_fixed(0, 0, 32, 16, "HI");
    hd_layout_init(&l, 32, 16, s, 1, WORK, sizeof WORK);
    n = hd_layout_render(&l, WORK, sizeof WORK); parse(WORK, (size_t)n, a, 1);
    CHECK(lit_cols(a[0].bm, 4, 32, 16, &f, &la) && la - f + 1 == 20);       /* 'H' 10 px + gap + 'I' without its blank edge columns */
    s[0] = hd_seg_fixed(0, 0, 32, 16, "HIJKL");              /* 29 px at 1x, 59 px at 2x */
    hd_layout_init(&l, 32, 16, s, 1, WORK, sizeof WORK);
    n = hd_layout_render(&l, WORK, sizeof WORK); parse(WORK, (size_t)n, a, 1);
    CHECK(lit_cols(a[0].bm, 4, 32, 16, &f, &la) && la - f + 1 <= 29);
}

/* ---- value formatting ------------------------------------------------------------------ */

static void test_format(void)
{
    hd_layout_t l;
    hd_segment_t s[1];
    char b[32];
    printf("  live value formatting and change detection\n");
    s[0] = hd_seg_live(0, 0, 64, 16, "Temp: {} C", b, sizeof b);
    s[0].vdecimals = 1;
    CHECK_EQ(hd_layout_init(&l, 64, 16, s, 1, WORK, sizeof WORK), HD_OK);
    CHECK(!strcmp(b, "Temp: -- C"));                         /* no value yet */
    CHECK_EQ(hd_layout_set_float(&l, &s[0], 23.46), 1);  CHECK(!strcmp(b, "Temp: 23.5 C"));
    CHECK_EQ(hd_layout_set_float(&l, &s[0], 23.4999), 0);   /* rounds to the same text */
    CHECK_EQ(hd_layout_set_float(&l, &s[0], -0.04), 1);  CHECK(!strcmp(b, "Temp: 0.0 C"));
    CHECK_EQ(hd_layout_set_float(&l, &s[0], -12.25), 1); CHECK(!strcmp(b, "Temp: -12.3 C"));
    CHECK_EQ(hd_layout_set_float(&l, &s[0], 0.05), 1);   CHECK(!strcmp(b, "Temp: 0.1 C"));
    s[0].vdecimals = 0; s[0].vwidth = 5;
    CHECK_EQ(hd_layout_set_int(&l, &s[0], 42), 1);       CHECK(!strcmp(b, "Temp:    42 C"));
    CHECK_EQ(hd_layout_set_int(&l, &s[0], 42), 0);
    s[0].vflags = HD_VF_ZERO;
    CHECK_EQ(hd_layout_set_int(&l, &s[0], -42), 1);      CHECK(!strcmp(b, "Temp: -0042 C"));
    CHECK_EQ(hd_layout_set_int(&l, &s[0], 123456), 1);   CHECK(!strcmp(b, "Temp: 123456 C"));   /* wider than width */
    s[0].vdecimals = 2; s[0].vwidth = 0; s[0].vflags = 0;
    CHECK_EQ(hd_layout_set_float(&l, &s[0], 1234.5678), 1); CHECK(!strcmp(b, "Temp: 1234.57 C"));
    CHECK_EQ(hd_layout_set_str(&l, &s[0], "OK"), 1);     CHECK(!strcmp(b, "Temp: OK C"));
    CHECK_EQ(hd_layout_set_str(&l, &s[0], "OK"), 0);
    CHECK_EQ(hd_layout_set_value(&l, &s[0], hd_value_str("A very long value that will not fit")), HD_ERR_BUF);
    CHECK(!strcmp(b, "Temp: OK C"));                         /* unchanged on overflow */
    CHECK_EQ(hd_layout_set_float(&l, &s[0], 1e30), 1);   CHECK(!strcmp(b, "Temp: -- C"));
    CHECK_EQ(hd_layout_set_int(&l, NULL, 1), HD_ERR_ARG);
    /* Arabic template with Arabic-Indic digits */
    s[0] = hd_seg_live(0, 0, 64, 16, "\xD8\xA7\xD9\x84\xD8\xAD\xD8\xB1\xD8\xA7\xD8\xB1\xD8\xA9 {}", b, sizeof b);
    s[0].vflags = HD_VF_ARABIC_DIGITS;
    CHECK_EQ(hd_layout_init(&l, 64, 16, s, 1, WORK, sizeof WORK), HD_OK);
    CHECK_EQ(hd_layout_set_int(&l, &s[0], 25), 1);
    CHECK(!strcmp(b + strlen(b) - 4, "\xD9\xA2\xD9\xA5"));  /* U+0662 U+0665 */
    {   /* FIXED/SCROLL text swap needs a buffer */
        char tb[16];
        hd_segment_t t[2];
        t[0] = hd_seg_fixed(0, 0, 64, 8, "ONE"); t[0].buf = tb; t[0].buf_cap = sizeof tb;
        t[1] = hd_seg_scroll(0, 8, 64, 8, "TWO");
        CHECK_EQ(hd_layout_init(&l, 64, 16, t, 2, WORK, sizeof WORK), HD_OK);
        CHECK(!strcmp(tb, "ONE"));
        CHECK_EQ(hd_layout_set_text(&l, &t[0], "ONE"), 0);
        CHECK_EQ(hd_layout_set_text(&l, &t[0], "UNO"), 1);
        CHECK(!strcmp(tb, "UNO"));
        CHECK_EQ(hd_layout_set_text(&l, &t[1], "X"), HD_ERR_ARG);
        CHECK_EQ(hd_layout_set_text(&l, &t[0], "THIS TEXT IS TOO LONG"), HD_ERR_BUF);
    }
}

/* ---- push against the fake card ------------------------------------------------------------ */

static void test_push(void)
{
    hd_layout_t l;
    hd_segment_t s[3];
    char b[16];
    hd_client_t c;
    unsigned frames_before;
    size_t bytes;
    unsigned fr;
    printf("  push: one upload per change, none when unchanged, rate limit\n");
    setup(&c);
    s[0] = hd_seg_fixed(0, 0, 64, 8, "COUNT");
    s[1] = hd_seg_scroll(0, 8, 32, 8, "HELLO");
    s[2] = hd_seg_live(32, 8, 32, 8, "{}", b, sizeof b);
    CHECK_EQ(hd_layout_init(&l, 64, 16, s, 3, WORK, sizeof WORK), HD_OK);
    CHECK(hd_layout_pending(&l));
    CHECK_EQ(hd_layout_push(&l, &c), 1);                      /* first push: whole screen */
    CHECK_EQ(l.uploads, 1);
    CHECK(F.file_len == l.last_file_len && !memcmp(F.file, WORK, F.file_len));
    CHECK_EQ(F.sent, 3);                                        /* START + 1 DATA + END */
    hd_layout_wire_cost(l.last_file_len, &fr, &bytes);
    CHECK_EQ(fr, 3);
    printf("    file %zu B -> %u frames, %zu B of requests\n", l.last_file_len, fr, bytes);
    /* nothing changed: no frames */
    F.clock += 10000;
    CHECK(!hd_layout_pending(&l));
    CHECK_EQ(hd_layout_push(&l, &c), 0);
    CHECK_EQ(F.sent, 3);
    /* same value as the "--" placeholder? no: an int differs; set it */
    CHECK_EQ(hd_layout_set_int(&l, &s[2], 1), 1);
    CHECK(hd_layout_pending(&l));
    CHECK_EQ(hd_layout_push(&l, &c), 1);
    CHECK_EQ(F.sent, 6);                                        /* exactly one more upload */
    CHECK(!memcmp(F.file, WORK, F.file_len));
    /* unchanged value: no push */
    CHECK_EQ(hd_layout_set_int(&l, &s[2], 1), 0);
    CHECK(!hd_layout_pending(&l));
    F.clock += 10000;
    CHECK_EQ(hd_layout_push(&l, &c), 0);
    CHECK_EQ(F.sent, 6);
    /* rate limit: change right after an upload waits, several changes coalesce into ONE upload */
    F.clock += 10000;
    CHECK_EQ(hd_layout_set_int(&l, &s[2], 2), 1);
    CHECK_EQ(hd_layout_push(&l, &c), 1);                       /* anchor: upload #3 */
    CHECK_EQ(F.sent, 9);
    F.clock += 100;
    CHECK_EQ(hd_layout_set_int(&l, &s[2], 3), 1);
    CHECK_EQ(hd_layout_push(&l, &c), 0);                       /* too early */
    CHECK_EQ(hd_layout_set_int(&l, &s[2], 4), 1);
    CHECK_EQ(hd_layout_push(&l, &c), 0);
    CHECK_EQ(F.sent, 9);
    CHECK(hd_layout_pending(&l));
    CHECK(hd_layout_wait_ms(&l, F.clock) > 0 && hd_layout_wait_ms(&l, F.clock) <= l.min_interval_ms);
    F.clock += l.min_interval_ms;
    CHECK_EQ(hd_layout_wait_ms(&l, F.clock), 0);
    CHECK_EQ(hd_layout_push(&l, &c), 1);
    CHECK_EQ(F.sent, 12);                                       /* 3 and 4 coalesced into one upload */
    CHECK(!strcmp(b, "4"));
    /* error: card rejects -> stays pending, retried only after the interval */
    F.clock += l.min_interval_ms;
    CHECK_EQ(hd_layout_set_int(&l, &s[2], 5), 1);
    F.status_next = HD_STATUS_SYSTEM_BUSY; F.status_times = 100;
    c.retries = 1;
    frames_before = F.sent;
    CHECK(hd_layout_push(&l, &c) < 0);
    CHECK(hd_layout_pending(&l));
    CHECK(F.sent > frames_before);
    frames_before = F.sent;
    CHECK_EQ(hd_layout_push(&l, &c), 0);                       /* backoff: no hammering */
    CHECK_EQ(F.sent, frames_before);
    F.status_times = 0;
    F.clock += l.min_interval_ms;
    CHECK_EQ(hd_layout_push(&l, &c), 1);
    CHECK(!hd_layout_pending(&l));
    /* force */
    frames_before = F.sent;
    CHECK_EQ(hd_layout_push_force(&l, &c), 1);
    CHECK_EQ(F.sent, frames_before + 3);
    CHECK_EQ(hd_layout_push(NULL, &c), HD_ERR_ARG);
}

static char ARBUF[32];

static void test_arabic(void)
{
    hd_layout_t l;
    hd_segment_t s[2];
    parsed_area_t a[2];
    uint8_t bits[64 * 2], ref[4096];
    int n, f, la, rn;
    hd_canvas_t cv;
    int w, h;
    printf("  Arabic: font choice, auto RTL, shaped digits (real fonts)\n");
    /* "salam" in a 16 px area: needs the 12 px Arabic font; RTL so START = right */
    s[0] = hd_seg_fixed(0, 0, 64, 16, "\xD8\xB3\xD9\x84\xD8\xA7\xD9\x85");
    CHECK_EQ(hd_layout_init(&l, 64, 16, s, 1, WORK, sizeof WORK), HD_OK);
    n = hd_layout_render(&l, WORK, sizeof WORK);
    CHECK_EQ(parse(WORK, (size_t)n, a, 1), 1);
    CHECK(lit_cols(a[0].bm, 8, 64, 16, &f, &la));
    CHECK(la >= 60);                                        /* hugs the right edge */
    CHECK(f > 20);                                          /* and is not the left-aligned 5x7 '?' row */
    s[0].align = HD_ALIGN_LEFT;                             /* explicit alignment wins over RTL start */
    n = hd_layout_render(&l, WORK, sizeof WORK); parse(WORK, (size_t)n, a, 1);
    lit_cols(a[0].bm, 8, 64, 16, &f, &la); CHECK(f <= 2 && la < 40);
    /* same file as the single-text API with the same text */
    {
        hd_text_opts_t o;
        s[0].align = HD_ALIGN_CENTER; s[0].speed = 10;
        n = hd_layout_render(&l, WORK, sizeof WORK);
        hd_text_opts_default(&o, 64, 16);
        rn = hd_text_build_file(ref, sizeof ref, &o, "\xD8\xB3\xD9\x84\xD8\xA7\xD9\x85");
        CHECK_EQ(n, rn);
        CHECK(n == rn && !memcmp(WORK, ref, (size_t)n));
    }
    /* Arabic template + Arabic-Indic digits: pixels equal an independent hd_text_draw of the formatted text */
    s[0] = hd_seg_live(0, 0, 64, 16, "\xD8\xB3 {}", ARBUF, sizeof ARBUF);
    s[0].vflags = HD_VF_ARABIC_DIGITS;
    CHECK_EQ(hd_layout_init(&l, 64, 16, s, 1, WORK, sizeof WORK), HD_OK);
    CHECK_EQ(hd_layout_set_int(&l, &s[0], 25), 1);
    n = hd_layout_render(&l, WORK, sizeof WORK);
    CHECK_EQ(parse(WORK, (size_t)n, a, 1), 1);
    {
        hd_font_t const *fnt = hd_font_fit(16, "\xD9\xA0", NULL);
        hd_canvas_init(&cv, bits, sizeof bits, 64, 16, 0);
        CHECK(fnt != NULL);
        CHECK_EQ(hd_text_measure(fnt, ARBUF, HD_DIR_RTL, &w, &h), HD_OK);
        hd_text_draw(&cv, fnt, ARBUF, 64 - w, (16 - h) / 2, HD_DIR_RTL);
        CHECK_MEM(a[0].bm, bits, 128);
    }
    CHECK_EQ(hd_layout_set_int(&l, &s[0], 26), 1);
    CHECK(strlen(ARBUF) == 2 + 1 + 4);
    /* text beyond the renderer's HD_TEXT_MAX_CHARS is rejected at validation, not at render time */
    {
        static char big[800];
        size_t k;
        for (k = 0; k + 2 < sizeof big - 1; k += 2) { big[k] = (char)0xD8; big[k + 1] = (char)0xB3; }
        s[0] = hd_seg_scroll(0, 0, 64, 16, big);
        CHECK_EQ(hd_layout_init(&l, 64, 16, s, 1, WORK, sizeof WORK), HD_ERR_ARG);
        CHECK(l.err_seg == 0 && l.err_msg);
    }
}

static void test_wire_cost(void)
{
    unsigned fr;
    size_t by;
    printf("  wire cost\n");
    hd_layout_wire_cost(233, &fr, &by);  CHECK_EQ(fr, 3); CHECK_EQ(by, 35 + 35 + 233 + 33);
    hd_layout_wire_cost(1000, &fr, &by); CHECK_EQ(fr, 3);
    hd_layout_wire_cost(1001, &fr, &by); CHECK_EQ(fr, 4);
    hd_layout_wire_cost(2500, &fr, &by); CHECK_EQ(fr, 5); CHECK_EQ(by, 35 + 3 * 35 + 2500 + 33);
}

int main(void)
{
    test_validate();
    test_render_matches_text_api();
    test_render_multi_area();
    test_alignment_and_rtl();
    test_format();
    test_arabic();
    test_push();
    test_wire_cost();
    HD_TEST_DONE();
}
