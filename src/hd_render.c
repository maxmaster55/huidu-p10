/* Text pipeline: UTF-8 -> codepoints -> Arabic shaping -> bidi (visual
 * order) -> glyphs on a canvas. Plain LTR text without RTL/Arabic content
 * skips the buffer (and its length limit) and is streamed. */
#include "huidu/hd_render.h"

#include <string.h>

#include "huidu/hd_transport.h"
#include "hd_unidata.h"

void hd_text_style_default(hd_text_style_t *s)
{
    if (!s) return;
    s->dir = HD_DIR_AUTO;
    s->scale = 1;
    s->marks = HD_MARKS_DROP;
    s->x_pct = 100;
}

typedef struct {
    const hd_font_t *f;
    hd_canvas_t *c;       /* NULL when only measuring */
    int x, y, scale, x_pct;
    int pen, center, tsb; /* font pixels */
    int has_base;
} pen_t;

static void blit(pen_t *p, const hd_glyph_t *g, int gx)
{
    unsigned row, col;
    int s = p->scale, dx, dy, dw, src;
    dw = ((int)g->w * p->x_pct + 50) / 100;
    if (dw < 1 && g->w) dw = 1;
    for (row = 0; row < g->h; row++)
        for (col = 0; col < (unsigned)dw; col++) {
            src = dw ? (int)col * (int)g->w / dw : 0;
            if (!hd_glyph_pixel(p->f, g, (unsigned)src, row)) continue;
            for (dy = 0; dy < s; dy++)
                for (dx = 0; dx < s; dx++)
                    hd_canvas_set(p->c, p->x + (gx + (int)col) * s + dx, p->y + (g->y + (int)row) * s + dy);
        }
}

static void emit(pen_t *p, uint32_t cp)
{
    const hd_glyph_t *g;
    if (hd_is_invisible(cp)) return;
    g = hd_font_glyph(p->f, cp);
    if (!g) {
        if (hd_bidi_class(cp) == HD_BC_NSM) return;   /* a missing mark is simply not drawn */
        g = hd_font_glyph_or_fallback(p->f, cp);
        if (!g) return;
    }
    {
        int xp = p->x_pct, adv, gx, cx;
        adv = ((int)g->adv * xp + 50) / 100;
        gx = ((int)g->x * xp + 50) / 100;
        cx = g->w ? gx + (((int)g->w * xp + 50) / 100) / 2 : adv / 2;
        if (g->adv == 0) {                            /* combining mark over the last base */
            if (p->c && p->has_base) blit(p, g, p->center + gx);
            return;
        }
        if (p->c) blit(p, g, p->pen + gx);
        p->center = p->pen + cx;
        {
            int dw = ((int)g->w * xp + 50) / 100;
            p->tsb = (g->w && gx + dw < adv) ? adv - (gx + dw) : 0;
        }
        p->has_base = 1;
        p->pen += adv;
    }
}

/* Text that bidi or shaping can change (RTL/Arabic content). */
static int needs_bidi(uint32_t cp)
{
    hd_bidi_class_t c;
    if (cp < 0x0590) return 0;
    if ((cp <= 0x08FF) || (cp >= 0xFB1D && cp <= 0xFDFF) || (cp >= 0xFE70 && cp <= 0xFEFF)) return 1;
    c = hd_bidi_class(cp);
    return c == HD_BC_R || c == HD_BC_AL || c == HD_BC_AN;
}

static int run(const hd_font_t *f, const char *s, size_t len, const hd_text_style_t *st, hd_canvas_t *c,
               int x, int y, int *w, int *h)
{
    hd_text_style_t def;
    pen_t p;
    size_t pos, i;
    int simple;

    if (!f || !s) return HD_ERR_ARG;
    if (!st) { hd_text_style_default(&def); st = &def; }
    if (len == HD_TEXT_NUL) len = strlen(s);
    memset(&p, 0, sizeof p);
    p.f = f; p.c = c; p.x = x; p.y = y;
    p.scale = st->scale ? st->scale : 1;
    p.x_pct = st->x_pct ? st->x_pct : 100;

    simple = st->dir != HD_DIR_RTL;
    for (pos = 0; simple && pos < len && s[pos];) {
        uint32_t cp;
        pos += hd_utf8_decode(s + pos, len - pos, &cp);
        if (needs_bidi(cp)) simple = 0;
    }
    if (simple) {
        for (pos = 0; pos < len && s[pos];) {
            uint32_t cp;
            pos += hd_utf8_decode(s + pos, len - pos, &cp);
            emit(&p, cp);
        }
    } else {
        uint32_t cps[HD_TEXT_MAX_CHARS];
        uint8_t lv[HD_TEXT_MAX_CHARS];
        int n = hd_utf8_to_cps(s, len, cps, HD_TEXT_MAX_CHARS);
        size_t m;
        if (n < 0) return n;
        m = hd_arabic_shape(cps, (size_t)n, st->marks);
        hd_bidi_reorder(cps, lv, m, st->dir);
        for (i = 0; i < m; i++) emit(&p, cps[i]);
    }
    if (w) *w = (p.pen - p.tsb) * p.scale;
    if (h) *h = f->height * p.scale;
    return (p.pen - p.tsb) * p.scale;
}

int hd_text_measure_ex(const hd_font_t *f, const char *utf8, size_t len, const hd_text_style_t *style,
                       int *w, int *h)
{
    int r = run(f, utf8, len, style, NULL, 0, 0, w, h);
    return r < 0 ? r : HD_OK;
}

int hd_text_draw_ex(hd_canvas_t *c, const hd_font_t *f, const char *utf8, size_t len, int x, int y,
                    const hd_text_style_t *style)
{
    if (!c || !c->bits) return HD_ERR_ARG;
    return run(f, utf8, len, style, c, x, y, NULL, NULL);
}

int hd_text_measure(const hd_font_t *f, const char *utf8, hd_dir_t dir, int *w, int *h)
{
    hd_text_style_t st;
    hd_text_style_default(&st);
    st.dir = dir;
    return hd_text_measure_ex(f, utf8, HD_TEXT_NUL, &st, w, h);
}

int hd_text_draw(hd_canvas_t *c, const hd_font_t *f, const char *utf8, int x, int y, hd_dir_t dir)
{
    hd_text_style_t st;
    hd_text_style_default(&st);
    st.dir = dir;
    return hd_text_draw_ex(c, f, utf8, HD_TEXT_NUL, x, y, &st);
}

/* ---- font coverage / selection ---------------------------------------- */

/* Glyphs of utf8 (after shaping) that f lacks; <0 on error. */
static int missing(const hd_font_t *f, const char *utf8)
{
    uint32_t cps[HD_TEXT_MAX_CHARS];
    size_t pos = 0, len, i, m;
    int n, miss = 0;
    if (!utf8) return 0;
    len = strlen(utf8);
    n = hd_utf8_to_cps(utf8, len, cps, HD_TEXT_MAX_CHARS);
    if (n < 0) {                         /* too long to shape: check the raw codepoints */
        while (pos < len) {
            uint32_t cp;
            pos += hd_utf8_decode(utf8 + pos, len - pos, &cp);
            if (!hd_is_invisible(cp) && !hd_font_glyph(f, cp)) miss++;
        }
        return miss;
    }
    m = hd_arabic_shape(cps, (size_t)n, HD_MARKS_DROP);
    for (i = 0; i < m; i++)
        if (!hd_is_invisible(cps[i]) && hd_bidi_class(cps[i]) != HD_BC_NSM && !hd_font_glyph(f, cps[i])) miss++;
    return miss;
}

int hd_font_covers(const hd_font_t *f, const char *utf8)
{
    return f && missing(f, utf8) == 0;
}

const hd_font_t *hd_font_fit(unsigned area_h, const char *utf8, unsigned *scale)
{
    static const hd_font_t *const fonts[] = {&hd_font_unifont16, &hd_font_arabic12, &hd_font_latin8, &hd_font_5x7};
    const hd_font_t *best = NULL;
    unsigned best_px = 0, best_s = 0, i;
    int best_miss = 0;
    for (i = 0; i < sizeof fonts / sizeof fonts[0]; i++) {
        const hd_font_t *f = fonts[i];
        unsigned s = area_h / f->height, px;
        int miss;
        if (s == 0) continue;
        if (s > 255) s = 255;
        px = s * f->height;
        miss = missing(f, utf8);
        /* fewer missing glyphs first, then taller; fonts are listed tallest-native first */
        if (!best || miss < best_miss || (miss == best_miss && px > best_px)) {
            best = f; best_px = px; best_s = s; best_miss = miss;
        }
    }
    if (scale) *scale = best ? best_s : 0;
    return best;
}
