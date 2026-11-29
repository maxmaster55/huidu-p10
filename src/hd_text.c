#include "huidu/hd_text.h"

#include <string.h>

static void put16(uint8_t *p, unsigned v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void put32(uint8_t *p, uint32_t v) { put16(p, v >> 16); put16(p + 2, v & 0xFFFFu); }
static unsigned round_up(unsigned v, unsigned m) { return (v + m - 1) / m * m; }

/* ---- canvas ------------------------------------------------------------ */

int hd_canvas_init(hd_canvas_t *c, uint8_t *bits, size_t cap, uint16_t w, uint16_t h, int column_major)
{
    size_t need;
    if (!c || !bits || !w || !h) return HD_ERR_ARG;
    if (column_major ? (h % 8) : (w % 8)) return HD_ERR_ARG;
    c->stride = column_major ? (uint16_t)(h / 8) : (uint16_t)(w / 8);
    need = column_major ? (size_t)c->stride * w : (size_t)c->stride * h;
    if (cap < need) return HD_ERR_BUF;
    c->bits = bits; c->w = w; c->h = h; c->column_major = column_major ? 1 : 0;
    memset(bits, 0, need);
    return HD_OK;
}

void hd_canvas_set(hd_canvas_t *c, int x, int y)
{
    if (x < 0 || y < 0 || x >= c->w || y >= c->h) return;
    if (c->column_major)
        c->bits[(size_t)x * c->stride + (unsigned)y / 8] |= (uint8_t)(0x80u >> ((unsigned)y % 8));
    else
        c->bits[(size_t)y * c->stride + (unsigned)x / 8] |= (uint8_t)(0x80u >> ((unsigned)x % 8));
}

unsigned hd_text_width(const char *s, unsigned scale)
{
    hd_text_style_t st;
    int w = 0;
    hd_text_style_default(&st);
    st.dir = HD_DIR_LTR;
    st.scale = (uint8_t)(scale ? scale : 1);
    if (!s || hd_text_measure_ex(&hd_font_5x7, s, HD_TEXT_NUL, &st, &w, NULL) != HD_OK) return 0;
    return (unsigned)w;
}

void hd_canvas_text(hd_canvas_t *c, int x, int y, const char *s, unsigned scale)
{
    hd_text_style_t st;
    hd_text_style_default(&st);
    st.dir = HD_DIR_LTR;
    st.scale = (uint8_t)(scale ? scale : 1);
    (void)hd_text_draw_ex(c, &hd_font_5x7, s, HD_TEXT_NUL, x, y, &st);
}

/* ---- program file --------------------------------------------------------- */

/* Rightmost lit column (row-major) / last non-empty column (column-major), -1 if blank. */
static int last_lit_x(const uint8_t *bm, size_t len, unsigned w, int column_major)
{
    int best = -1;
    if (column_major) {
        unsigned stride = w ? (unsigned)(len / w) : 0, x, b;
        for (x = 0; x < w; x++)
            for (b = 0; b < stride; b++)
                if (bm[(size_t)x * stride + b]) { best = (int)x; break; }
    } else {
        unsigned stride = w / 8, rows = stride ? (unsigned)(len / stride) : 0, y, b;
        for (y = 0; y < rows; y++)
            for (b = 0; b < stride; b++) {
                uint8_t v = bm[(size_t)y * stride + b];
                unsigned bit;
                for (bit = 0; bit < 8 && v; bit++)
                    if (v & (0x80u >> bit)) { if ((int)(b * 8 + bit) > best) best = (int)(b * 8 + bit); }
            }
    }
    return best;
}

int hd_build_program(uint8_t *out, size_t cap, const hd_program_t *p)
{
    size_t total, off;
    unsigned content;
    int last;
    uint8_t *hp, *ha, *it;
    if (!out || !p || !p->bitmap || p->bitmap_w == 0 || p->bitmap_len == 0) return HD_ERR_ARG;
    total = HD_FILE_OVERHEAD + p->bitmap_len;
    if (cap < total) return HD_ERR_BUF;
    if (p->bitmap != out + HD_FILE_OVERHEAD) memmove(out + HD_FILE_OVERHEAD, p->bitmap, p->bitmap_len);
    last = last_lit_x(out + HD_FILE_OVERHEAD, p->bitmap_len, p->bitmap_w, p->column_major);
    content = last < 0 ? 0u : (unsigned)last;
    if (p->column_major) {
        content = (unsigned)(last < 0 ? 0 : last + 4);
        if (content > p->bitmap_w) content = p->bitmap_w;
    }
    memset(out, 0, HD_FILE_OVERHEAD - 0);

    /* HC: screen file, 1 program at offset 31 */
    out[0] = 'H'; out[1] = 'C'; out[2] = 27; put16(out + 3, 1); put32(out + 5, 0xFFFFFFFFu);
    put16(out + 9, 3); put32(out + 27, 31);
    hp = out + 31;
    /* HP: program, 59-byte header + 1 (no border) + area offset + FFFFFFFF; area at 68 */
    hp[0] = 'H'; hp[1] = 'P'; put16(hp + 2, 59); hp[4] = 1;
    hp[5] = 0; hp[9] = 0x01; hp[10] = 0x51; hp[11] = 0x7F;       /* 0 .. 86399 s */
    hp[12] = 0; hp[13] = 0; hp[14] = 0x02; hp[15] = 0x58;        /* duration 600 s */
    hp[16] = 0x7F;                                                /* every day */
    memcpy(hp + 34, p->uuid, 16);
    hp[50] = 0xFF;
    hp[59] = 0;                                                   /* no border */
    put32(hp + 60, 68); put32(hp + 64, 0xFFFFFFFFu);
    ha = hp + 68;
    /* HA: area, 37-byte header + 1 item offset (41) */
    ha[0] = 'H'; ha[1] = 'A'; put16(ha + 2, 37);
    put16(ha + 4, p->x); put16(ha + 6, p->y); put16(ha + 8, p->w); put16(ha + 10, p->h);
    put16(ha + 12, 1);
    put32(ha + 37, 41);
    it = ha + 41;
    /* text item: 27 + 2K header (K = 1 page) */
    put16(it, 22); it[2] = 0x30; put16(it + 3, 1); put16(it + 5, 1);
    it[7] = 0; it[8] = 1; put16(it + 9, 0xFFFF);
    put32(it + 11, (uint32_t)p->bitmap_len); put32(it + 15, 29);
    it[19] = 0; put16(it + 20, content);
    it[22] = p->effect; it[23] = 201;
    put16(it + 24, p->speed ? p->speed : 10);
    it[26] = p->hold_s ? p->hold_s : 3;
    put16(it + 27, 0);
    off = (size_t)(it + 29 - out);
    return off == HD_FILE_OVERHEAD ? (int)total : HD_ERR_PROTO;
}

void hd_text_opts_default(hd_text_opts_t *o, uint16_t screen_w, uint16_t screen_h)
{
    memset(o, 0, sizeof *o);
    o->screen_w = screen_w; o->screen_h = screen_h;
    o->effect = HD_FX_AUTO;
    o->speed = 10; o->hold_s = 3;
    o->file_id = 1;
    o->font = NULL;
    o->font_size = HD_FONT_AUTO;
    o->dir = HD_DIR_AUTO;
    o->marks = HD_MARKS_DROP;
}

/* Font + scale for the options: an explicit font, else the legacy 5x7 when
 * it covers the text, else the requested size class or the best fit. */
static const hd_font_t *pick_font(const hd_text_opts_t *o, const char *text, unsigned ah, unsigned *scale)
{
    const hd_font_t *f = o->font;
    if (!f && hd_font_covers(&hd_font_5x7, text)) f = &hd_font_5x7;
    if (!f && o->font_size != HD_FONT_AUTO) f = hd_font_by_size((hd_font_size_t)o->font_size);
    if (!f) {
        f = hd_font_fit(ah, text, scale);
        if (o->scale) *scale = o->scale;
        return f;
    }
    *scale = o->scale ? o->scale : ah / f->height;
    return f;
}

int hd_text_build_file(uint8_t *out, size_t cap, const hd_text_opts_t *o, const char *text)
{
    hd_program_t p;
    hd_canvas_t cv;
    hd_text_style_t st;
    const hd_font_t *font;
    uint16_t aw, ah;
    unsigned scale = 0, tw, shift;
    uint8_t fx;
    int r, ty, w;

    if (!out || !o || !text || !o->screen_w || !o->screen_h) return HD_ERR_ARG;
    aw = o->w ? o->w : (uint16_t)(o->screen_w - o->x);
    ah = o->h ? o->h : (uint16_t)(o->screen_h - o->y);
    if ((unsigned)o->x + aw > o->screen_w || (unsigned)o->y + ah > o->screen_h) return HD_ERR_ARG;
    font = pick_font(o, text, ah, &scale);
    if (!font || scale == 0 || scale > 255 || font->height * scale > ah) return HD_ERR_ARG;
    hd_text_style_default(&st);
    st.dir = (hd_dir_t)o->dir;
    st.scale = (uint8_t)scale;
    st.marks = o->marks;
    r = hd_text_measure_ex(font, text, HD_TEXT_NUL, &st, &w, NULL);
    if (r != HD_OK) return r;
    tw = (unsigned)w;
    fx = o->effect;
    if (fx == HD_FX_AUTO) fx = tw <= aw ? HD_FX_STATIC : HD_FX_MARQUEE_LEFT;

    memset(&p, 0, sizeof p);
    p.x = o->x; p.y = o->y; p.w = aw; p.h = ah;
    p.effect = fx; p.speed = o->speed; p.hold_s = o->hold_s;
    memcpy(p.uuid, o->uuid, 16);
    ty = (int)(ah - font->height * scale) / 2;

    if (cap < HD_FILE_OVERHEAD) return HD_ERR_BUF;
    if (fx == HD_FX_MARQUEE_LEFT || fx == 203) {
        unsigned cols = tw + 1, h32 = round_up(ah, 32);
        if (cols > 0xFFFFu) return HD_ERR_BUF;
        r = hd_canvas_init(&cv, out + HD_FILE_OVERHEAD, cap - HD_FILE_OVERHEAD, (uint16_t)cols, (uint16_t)h32, 1);
        if (r != HD_OK) return r;
        r = hd_text_draw_ex(&cv, font, text, HD_TEXT_NUL, 0, ty, &st);
        p.bitmap_w = (uint16_t)cols; p.column_major = 1;
        p.bitmap_len = (size_t)cv.stride * cols;
    } else {
        /* page: area width + x%32 shift, rounded up to a multiple of 32; RTL text
         * that overflows keeps its start (right edge) visible */
        int tx;
        shift = o->x % 32;
        r = hd_canvas_init(&cv, out + HD_FILE_OVERHEAD, cap - HD_FILE_OVERHEAD,
                           (uint16_t)round_up(aw + shift, 32), ah, 0);
        if (r != HD_OK) return r;
        if (tw < aw) tx = (int)(shift + (aw - tw) / 2);
        else if (hd_text_base_dir(text, HD_TEXT_NUL) == HD_DIR_RTL && o->dir != HD_DIR_LTR) tx = (int)(shift + aw) - (int)tw;
        else tx = (int)shift;
        r = hd_text_draw_ex(&cv, font, text, HD_TEXT_NUL, tx, ty, &st);
        p.bitmap_w = cv.w;
        p.bitmap_len = (size_t)cv.stride * ah;
    }
    if (r < 0) return r;
    p.bitmap = out + HD_FILE_OVERHEAD;
    return hd_build_program(out, cap, &p);
}
