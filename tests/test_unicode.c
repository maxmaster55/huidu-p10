/* UTF-8 decoding, Arabic shaping, bidi ordering, fonts and golden 16 px
 * renderings (ASCII art below: '#' = lit). */
#include <stdlib.h>

#include "hd_test.h"
#include "huidu/hd_render.h"
#include "huidu/hd_text.h"

/* ---- UTF-8 ------------------------------------------------------------- */

/* Decode exactly n bytes from a heap copy without a terminator, so ASan
 * flags any read past the end. */
static int dec(const char *bytes, size_t n, uint32_t *out, size_t cap)
{
    char *b = (char *)malloc(n ? n : 1);
    int r;
    memcpy(b, bytes, n);
    r = hd_utf8_to_cps(b, n, out, cap);
    free(b);
    return r;
}

#define DEC_EQ(bytes, ...) do { \
    static const uint32_t want_[] = {__VA_ARGS__}; uint32_t got_[16]; \
    int n_ = dec(bytes, sizeof(bytes) - 1, got_, 16); \
    CHECK_EQ(n_, (int)(sizeof want_ / sizeof want_[0])); \
    if (n_ == (int)(sizeof want_ / sizeof want_[0])) CHECK_MEM(got_, want_, sizeof want_); \
} while (0)

static void test_utf8(void)
{
    uint32_t cp, buf[4];
    printf("  utf-8\n");
    DEC_EQ("A\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80", 'A', 0xE9, 0x20AC, 0x1F600);
    DEC_EQ("\xF4\x8F\xBF\xBF", 0x10FFFF);                      /* highest codepoint */
    DEC_EQ("\xEF\xBB\xBF", 0xFEFF);                            /* BOM decodes (not drawn) */
    DEC_EQ("\xC0\x80", 0xFFFD, 0xFFFD);                        /* overlong NUL */
    DEC_EQ("\xC1\xBF", 0xFFFD, 0xFFFD);
    DEC_EQ("\xE0\x80\x80", 0xFFFD, 0xFFFD, 0xFFFD);            /* overlong 3-byte */
    DEC_EQ("\xF0\x80\x80\x80", 0xFFFD, 0xFFFD, 0xFFFD, 0xFFFD);
    DEC_EQ("\xED\xA0\x80", 0xFFFD, 0xFFFD, 0xFFFD);            /* surrogate D800 */
    DEC_EQ("\xF4\x90\x80\x80", 0xFFFD, 0xFFFD, 0xFFFD, 0xFFFD);/* > U+10FFFF */
    DEC_EQ("\xF5\xFE\xFF", 0xFFFD, 0xFFFD, 0xFFFD);
    DEC_EQ("\x80\xBF", 0xFFFD, 0xFFFD);                        /* stray continuations */
    DEC_EQ("\xE2\x82" "A", 0xFFFD, 'A');                       /* maximal subpart -> one U+FFFD */
    DEC_EQ("\xF0\x9F\x98", 0xFFFD);                            /* truncated at the end */
    DEC_EQ("\xE2", 0xFFFD);
    DEC_EQ("\xC3", 0xFFFD);
    DEC_EQ("a\xC3" "b", 'a', 0xFFFD, 'b');
    CHECK_EQ(hd_utf8_decode("x", 0, &cp), 0);
    CHECK_EQ(hd_utf8_decode("\xE2\x82\xAC", 2, &cp), 2);       /* len cuts the sequence */
    CHECK_EQ(cp, 0xFFFD);
    CHECK_EQ(hd_utf8_to_cps("ab\0cd", 5, buf, 4), 2);          /* stops at NUL */
    CHECK_EQ(hd_utf8_to_cps("abcde", HD_TEXT_NUL, buf, 4), HD_ERR_BUF);
    CHECK_EQ(hd_utf8_to_cps("abcde", HD_TEXT_NUL, NULL, 0), 5);/* count only */
    CHECK_EQ(hd_utf8_to_cps(NULL, 0, buf, 4), HD_ERR_ARG);
}

/* ---- shaping ----------------------------------------------------------- */

static size_t shape(const char *s, unsigned marks, uint32_t *out)
{
    int n = hd_utf8_to_cps(s, HD_TEXT_NUL, out, 32);
    return n < 0 ? 0 : hd_arabic_shape(out, (size_t)n, marks);
}

#define SHAPE_EQ(s, marks, ...) do { \
    static const uint32_t want_[] = {__VA_ARGS__}; uint32_t got_[32]; size_t i_; \
    size_t n_ = shape(s, marks, got_); \
    CHECK_EQ(n_, sizeof want_ / sizeof want_[0]); \
    if (n_ == sizeof want_ / sizeof want_[0]) CHECK_MEM(got_, want_, sizeof want_); \
    else { for (i_ = 0; i_ < n_; i_++) printf(" %04X", (unsigned)got_[i_]); printf("\n"); } \
} while (0)

static void test_shaping(void)
{
    printf("  arabic shaping\n");
    /* seen initial + lam-alef final + meem isolated */
    SHAPE_EQ("سلام", HD_MARKS_DROP, 0xFEB3, 0xFEFC, 0xFEE1);
    SHAPE_EQ("لا", HD_MARKS_DROP, 0xFEFB);                      /* isolated lam-alef */
    SHAPE_EQ("لأ", HD_MARKS_DROP, 0xFEF7);
    SHAPE_EQ("لإ", HD_MARKS_DROP, 0xFEF9);
    SHAPE_EQ("لآ", HD_MARKS_DROP, 0xFEF5);
    SHAPE_EQ("كلا", HD_MARKS_DROP, 0xFEDB, 0xFEFC);            /* kaf initial + final lam-alef */
    SHAPE_EQ("محمد", HD_MARKS_DROP, 0xFEE3, 0xFEA4, 0xFEE4, 0xFEAA);
    /* harakat: dropped, or kept in place without changing the joining */
    SHAPE_EQ("مُحَمَّد", HD_MARKS_DROP, 0xFEE3, 0xFEA4, 0xFEE4, 0xFEAA);
    SHAPE_EQ("مُحَمَّد", HD_MARKS_DRAW, 0xFEE3, 0x064F, 0xFEA4, 0x064E, 0xFEE4, 0x064E, 0x0651, 0xFEAA);
    SHAPE_EQ("لَا", HD_MARKS_DRAW, 0xFEFB, 0x064E);             /* mark between lam and alef */
    SHAPE_EQ("بـب", HD_MARKS_DROP, 0xFE91, 0x0640, 0xFE90);     /* tatweel joins both sides */
    SHAPE_EQ("دب", HD_MARKS_DROP, 0xFEA9, 0xFE8F);              /* dal does not join forward */
    SHAPE_EQ("بيت", HD_MARKS_DROP, 0xFE91, 0xFEF4, 0xFE96);
    SHAPE_EQ("ء", HD_MARKS_DROP, 0xFE80);
    SHAPE_EQ("پی", HD_MARKS_DROP, 0xFB58, 0xFBFD);              /* Persian peh + farsi yeh */
    SHAPE_EQ("ب\xE2\x80\x8C" "ب", HD_MARKS_DROP, 0xFE8F, 0x200C, 0xFE8F); /* ZWNJ breaks */
    SHAPE_EQ("ab 12", HD_MARKS_DROP, 'a', 'b', ' ', '1', '2');  /* non-Arabic untouched */
}

/* ---- bidi -------------------------------------------------------------- */

static size_t visual(const char *s, hd_dir_t dir, uint32_t *out, hd_dir_t *base)
{
    uint8_t lv[64];
    int n = hd_utf8_to_cps(s, HD_TEXT_NUL, out, 64);
    size_t m = n < 0 ? 0 : hd_arabic_shape(out, (size_t)n, HD_MARKS_DROP);
    *base = hd_bidi_reorder(out, lv, m, dir);
    return m;
}

#define VIS_EQ(s, dir, wantbase, ...) do { \
    static const uint32_t want_[] = {__VA_ARGS__}; uint32_t got_[64]; hd_dir_t b_; size_t i_; \
    size_t n_ = visual(s, dir, got_, &b_); \
    CHECK_EQ(b_, wantbase); \
    CHECK_EQ(n_, sizeof want_ / sizeof want_[0]); \
    if (n_ == sizeof want_ / sizeof want_[0] && memcmp(got_, want_, sizeof want_)) { \
        CHECK(0); for (i_ = 0; i_ < n_; i_++) printf(" %04X", (unsigned)got_[i_]); printf("\n"); } \
} while (0)

/* الحرارة shaped, logical: alef, lam-init, hah-med, reh-fin, alef, reh, teh marbuta */
#define HARARA_VIS 0xFE93, 0xFEAD, 0xFE8D, 0xFEAE, 0xFEA4, 0xFEDF, 0xFE8D

static void test_bidi(void)
{
    printf("  bidi\n");
    /* LTR paragraph (first strong = 'T'): Arabic word reversed in place */
    VIS_EQ("Temp 25° الحرارة", HD_DIR_AUTO, HD_DIR_LTR,
           'T', 'e', 'm', 'p', ' ', '2', '5', 0xB0, ' ', HARARA_VIS);
    /* RTL paragraph: the number stays LTR and ends up on the left. After
     * Arabic letters 25 is an Arabic number (W2), so the degree sign is a
     * neutral and goes to its left, exactly as in full UAX #9. */
    VIS_EQ("الحرارة 25°", HD_DIR_AUTO, HD_DIR_RTL, 0xB0, '2', '5', ' ', HARARA_VIS);
    /* forced RTL on the mixed string: runs swap, each keeps its own order */
    VIS_EQ("Temp 25° الحرارة", HD_DIR_RTL, HD_DIR_RTL,
           HARARA_VIS, ' ', 'T', 'e', 'm', 'p', ' ', '2', '5', 0xB0);
    /* brackets mirror in RTL runs; Arabic-Indic digits (AN) stay LTR */
    VIS_EQ("(لا) ١٢٣", HD_DIR_AUTO, HD_DIR_RTL, 0x0661, 0x0662, 0x0663, ' ', '(', 0xFEFB, ')');
    /* number with separators inside Arabic text */
    VIS_EQ("سعر 1,250.5", HD_DIR_AUTO, HD_DIR_RTL,
           '1', ',', '2', '5', '0', '.', '5', ' ', 0xFEAE, 0xFECC, 0xFEB3);
    /* Latin inside Arabic */
    VIS_EQ("لا OK", HD_DIR_AUTO, HD_DIR_RTL, 'O', 'K', ' ', 0xFEFB);
    /* Arabic inside Latin, neutral between them follows the base */
    VIS_EQ("a لا b", HD_DIR_AUTO, HD_DIR_LTR, 'a', ' ', 0xFEFB, ' ', 'b');
    /* pure LTR stays unchanged, empty and neutral-only strings default to LTR */
    VIS_EQ("abc (1)", HD_DIR_AUTO, HD_DIR_LTR, 'a', 'b', 'c', ' ', '(', '1', ')');
    VIS_EQ("12 ", HD_DIR_AUTO, HD_DIR_LTR, '1', '2', ' ');
    VIS_EQ("12", HD_DIR_RTL, HD_DIR_RTL, '1', '2');
    CHECK_EQ(hd_text_base_dir("123 abc", HD_TEXT_NUL), HD_DIR_LTR);
    CHECK_EQ(hd_text_base_dir("123 لا abc", HD_TEXT_NUL), HD_DIR_RTL);
    CHECK_EQ(hd_text_base_dir("", HD_TEXT_NUL), HD_DIR_LTR);
}

/* ---- fonts ------------------------------------------------------------- */

static void test_fonts(void)
{
    unsigned s = 99;
    const hd_glyph_t *g;
    printf("  fonts\n");
    CHECK(hd_font_glyph(&hd_font_5x7, 'A') != NULL);
    CHECK(hd_font_glyph(&hd_font_5x7, 0x7F) == NULL);
    CHECK(hd_font_glyph(&hd_font_5x7, 0x1F) == NULL);
    CHECK(hd_font_glyph_or_fallback(&hd_font_5x7, 0x0628) == hd_font_glyph(&hd_font_5x7, '?'));
    g = hd_font_glyph(&hd_font_5x7, 'H');
    CHECK_EQ(hd_glyph_pixel(&hd_font_5x7, g, 0, 0), 1);
    CHECK_EQ(hd_glyph_pixel(&hd_font_5x7, g, 2, 0), 0);
    CHECK_EQ(hd_glyph_pixel(&hd_font_5x7, g, 2, 3), 1);
    CHECK_EQ(hd_glyph_pixel(&hd_font_5x7, g, 5, 0), 0);        /* out of the glyph */
    {   /* every subset codepoint is reachable through the binary search */
        static const hd_font_t *const all[] = {&hd_font_latin8, &hd_font_arabic12, &hd_font_unifont16};
        unsigned i, r, k, bad = 0;
        for (i = 0; i < 3; i++) {
            const hd_font_t *f = all[i];
            for (r = 0; r < f->nranges; r++) {
                if (r) CHECK(f->ranges[r].first >= f->ranges[r - 1].first + f->ranges[r - 1].count);
                for (k = 0; k < f->ranges[r].count; k++) {
                    const hd_glyph_t *q = hd_font_glyph(f, f->ranges[r].first + k);
                    if (q != &f->glyphs[f->ranges[r].glyph + k]) bad++;
                    else if (q->y + q->h > f->height) bad++;
                }
            }
            CHECK(hd_font_glyph(f, 'A') && hd_font_glyph(f, 0xE9));
        }
        CHECK_EQ(bad, 0);
        for (i = 0x0621; i <= 0x064A; i++)
            if (i < 0x063B || i > 0x0640) CHECK(hd_font_glyph(&hd_font_unifont16, i) != NULL);
        for (i = 0xFE80; i <= 0xFEFC; i++) {
            CHECK(hd_font_glyph(&hd_font_unifont16, i) != NULL);
            CHECK(hd_font_glyph(&hd_font_arabic12, i) != NULL);
        }
    }
    CHECK(hd_font_covers(&hd_font_unifont16, "Temp 25° الحرارة"));
    CHECK(!hd_font_covers(&hd_font_5x7, "Temp 25°"));
    CHECK(hd_font_covers(&hd_font_5x7, "Temp 25"));
    CHECK(hd_font_by_size(HD_FONT_16) == &hd_font_unifont16);
    CHECK(hd_font_by_size(HD_FONT_AUTO) == NULL);
    /* fit by area height */
    CHECK(hd_font_fit(16, "مرحبا", &s) == &hd_font_unifont16); CHECK_EQ(s, 1);
    CHECK(hd_font_fit(32, "مرحبا", &s) == &hd_font_unifont16); CHECK_EQ(s, 2);
    CHECK(hd_font_fit(15, "مرحبا", &s) == &hd_font_arabic12); CHECK_EQ(s, 1);
    CHECK(hd_font_fit(16, "HI", &s) == &hd_font_unifont16);   /* native 16 beats 8 x 2 */
    CHECK(hd_font_fit(10, "Hé", &s) == &hd_font_latin8);      /* 5x7 lacks é */
    CHECK(hd_font_fit(7, "HI", &s) == &hd_font_5x7); CHECK_EQ(s, 1);
    CHECK(hd_font_fit(6, "HI", &s) == NULL); CHECK_EQ(s, 0);
}

/* ---- rendering ---------------------------------------------------------- */

static uint8_t BITS[4096];

static int render(hd_canvas_t *c, const hd_font_t *f, const char *s, const hd_text_style_t *st)
{
    int w, h;
    if (hd_text_measure_ex(f, s, HD_TEXT_NUL, st, &w, &h) != HD_OK) return -1;
    if (hd_canvas_init(c, BITS, sizeof BITS, (uint16_t)((w + 8) & ~7), (uint16_t)h, 0) != HD_OK) return -1;
    return hd_text_draw_ex(c, f, s, HD_TEXT_NUL, 0, 0, st);
}

static int pix(const hd_canvas_t *c, int x, int y)
{
    return (c->bits[(size_t)y * c->stride + (unsigned)x / 8] >> (7 - x % 8)) & 1;
}

static void check_golden(const char *s, const char *const *rows, int nrows)
{
    hd_canvas_t c;
    int w = render(&c, &hd_font_unifont16, s, NULL), x, y, bad = 0;
    CHECK_EQ(w, (int)strlen(rows[0]));
    CHECK_EQ(c.h, nrows);
    if (w != (int)strlen(rows[0]) || c.h != nrows) return;
    for (y = 0; y < nrows; y++)
        for (x = 0; x < w; x++) bad += pix(&c, x, y) != (rows[y][x] == '#');
    CHECK_EQ(bad, 0);
    if (bad)
        for (y = 0; y < nrows; y++) {
            for (x = 0; x < w; x++) putchar(pix(&c, x, y) ? '#' : '.');
            putchar('\n');
        }
}

static const char *const SALAM[16] = { /* سلام: seen-initial, lam-alef final, meem (right to left) */
    ".......................",
    ".......................",
    ".......................",
    "..............#........",
    "..............#........",
    "..........#...#........",
    "...........#..#........",
    "............#.#.......#",
    "...###......###...#.#.#",
    ".....##.....#.#...#.#.#",
    "...####....#..########.",
    "..#......##............",
    "..#....................",
    "..#....................",
    "..#....................",
    "..#....................",
};

static const char *const TEMP[16] = { /* "25° حرارة": RTL base, so the number (read first) is on the right */
    "......................................................................",
    "......................................................................",
    "......................................................................",
    "....................#.................................................",
    "..#..#..............#.............................####...######....##.",
    "....................#............................#....#..#........#..#",
    "...#................#............................#....#..#........#..#",
    "...##...............#.................................#..#.........##.",
    "..#..#.......#......#........#...###................##...#####........",
    "..#..#........#.....#.........#.....##.............#..........#.......",
    "..####........#.....#.........########............#...........#.......",
    "..............#...............#..................#............#.......",
    ".............#...............#...................#.......#....#.......",
    ".........#..#............#..#....................######...####........",
    "..........##..............##..........................................",
    "......................................................................",
};

static void test_render(void)
{
    hd_canvas_t c;
    hd_text_style_t st;
    int w, h, w1, x, y, lit;
    printf("  rendering (16 px golden)\n");
    check_golden("سلام", SALAM, 16);
    check_golden("25° حرارة", TEMP, 16);

    /* measure: 5x7 matches the legacy width, scale multiplies */
    CHECK_EQ(hd_text_measure(&hd_font_5x7, "HI", HD_DIR_AUTO, &w, &h), HD_OK);
    CHECK_EQ(w, 11); CHECK_EQ(h, 7);
    hd_text_style_default(&st); st.scale = 3;
    CHECK_EQ(hd_text_measure_ex(&hd_font_5x7, "HI", HD_TEXT_NUL, &st, &w, &h), HD_OK);
    CHECK_EQ(w, 33); CHECK_EQ(h, 21);
    CHECK_EQ(hd_text_measure_ex(&hd_font_5x7, "HIxx", 2, NULL, &w, NULL), HD_OK); /* explicit length */
    CHECK_EQ(w, 11);
    CHECK_EQ(hd_text_measure(&hd_font_unifont16, "", HD_DIR_AUTO, &w, &h), HD_OK);
    CHECK_EQ(w, 0); CHECK_EQ(h, 16);
    CHECK_EQ(hd_text_measure(NULL, "x", HD_DIR_AUTO, &w, &h), HD_ERR_ARG);
    /* direction changes the order, so the width only by the side bearing of
     * the last glyph on the right */
    hd_text_measure(&hd_font_unifont16, "Temp 25° الحرارة", HD_DIR_LTR, &w, NULL);
    hd_text_measure(&hd_font_unifont16, "Temp 25° الحرارة", HD_DIR_RTL, &w1, NULL);
    CHECK(w - w1 <= 2 && w1 - w <= 2);
    /* harakat: dropped by default, drawn above the letters on request */
    hd_text_measure(&hd_font_unifont16, "مُحَمَّد", HD_DIR_AUTO, &w, NULL);
    hd_text_measure(&hd_font_unifont16, "محمد", HD_DIR_AUTO, &w1, NULL);
    CHECK_EQ(w, w1);
    hd_text_style_default(&st); st.marks = HD_MARKS_DRAW;
    render(&c, &hd_font_unifont16, "مُحَمَّد", &st);
    for (lit = 0, y = 0; y < 3; y++) for (x = 0; x < c.w; x++) lit += pix(&c, x, y);
    CHECK(lit > 0);                                       /* shadda/fatha above the line */
    render(&c, &hd_font_unifont16, "مُحَمَّد", NULL);
    for (lit = 0, y = 0; y < 3; y++) for (x = 0; x < c.w; x++) lit += pix(&c, x, y);
    CHECK_EQ(lit, 0);
    /* clipping: drawing far outside does not crash or touch the canvas */
    hd_canvas_init(&c, BITS, sizeof BITS, 32, 16, 0);
    CHECK(hd_text_draw(&c, &hd_font_unifont16, "مرحبا", -500, -500, HD_DIR_AUTO) > 0);
    CHECK(hd_text_draw(&c, &hd_font_unifont16, "مرحبا", 30, 10, HD_DIR_AUTO) > 0);
    hd_canvas_init(&c, BITS, sizeof BITS, 32, 16, 1);       /* column-major canvas too */
    CHECK(hd_text_draw(&c, &hd_font_arabic12, "مرحبا 12", 0, 2, HD_DIR_AUTO) > 0);
    /* length limit: long RTL text is refused, long Latin is streamed */
    {
        static char big[HD_TEXT_MAX_CHARS * 2 + 8];
        size_t i;
        for (i = 0; i < HD_TEXT_MAX_CHARS + 2; i++) big[i] = 'a';
        big[i] = 0;
        CHECK_EQ(hd_text_measure(&hd_font_5x7, big, HD_DIR_AUTO, &w, NULL), HD_OK);
        CHECK_EQ(w, (HD_TEXT_MAX_CHARS + 2) * 6 - 1);
        memcpy(big, "\xD8\xA8", 2);                           /* one Arabic letter -> bidi path */
        CHECK_EQ(hd_text_measure(&hd_font_5x7, big, HD_DIR_AUTO, &w, NULL), HD_ERR_BUF);
        CHECK(hd_text_draw(&c, &hd_font_5x7, big, 0, 0, HD_DIR_AUTO) == HD_ERR_BUF);
    }
}

/* ---- program file with Unicode text ----------------------------------- */

static void test_build(void)
{
    static uint8_t out[8192];
    hd_text_opts_t o;
    int n, w;
    printf("  hd_text_build_file with Arabic\n");
    hd_text_opts_default(&o, 32, 16);
    n = hd_text_build_file(out, sizeof out, &o, "سلام");   /* auto font -> unifont16 */
    CHECK_EQ(n, 233);
    CHECK_EQ(out[140 + 22], HD_FX_STATIC);
    /* 16 px font fills the P10 height: some pixel in the top half and in row 15 */
    {
        const uint8_t *bm = out + HD_FILE_OVERHEAD;
        int any15 = bm[15 * 4] | bm[15 * 4 + 1] | bm[15 * 4 + 2] | bm[15 * 4 + 3];
        CHECK(any15 != 0);
    }
    /* long Arabic -> marquee, width = measured width + 1 column */
    n = hd_text_build_file(out, sizeof out, &o, "أهلا وسهلا بكم في المعرض");
    CHECK_EQ(out[140 + 22], HD_FX_MARQUEE_LEFT);
    hd_text_measure(&hd_font_unifont16, "أهلا وسهلا بكم في المعرض", HD_DIR_AUTO, &w, NULL);
    CHECK_EQ(n, (int)(HD_FILE_OVERHEAD + 4u * (unsigned)(w + 1)));
    /* explicit size class and explicit font */
    o.font_size = HD_FONT_12; o.effect = HD_FX_STATIC;
    CHECK(hd_text_build_file(out, sizeof out, &o, "سلام") > 0);
    o.font = &hd_font_latin8; o.scale = 2;
    CHECK_EQ(hd_text_build_file(out, sizeof out, &o, "Hé"), 233);
    o.scale = 3;                                           /* 24 px does not fit 16 */
    CHECK_EQ(hd_text_build_file(out, sizeof out, &o, "Hé"), HD_ERR_ARG);
    /* legacy ASCII path unchanged: 5x7 at scale 2 */
    hd_text_opts_default(&o, 32, 16);
    CHECK_EQ(hd_text_build_file(out, sizeof out, &o, "HI"), 233);
}

int main(void)
{
    test_utf8();
    test_shaping();
    test_bidi();
    test_fonts();
    test_render();
    test_build();
    HD_TEST_DONE();
}
