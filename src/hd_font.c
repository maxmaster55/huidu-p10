/* Codepoint -> glyph lookup for hd_font_t (binary search over ranges). */
#include "huidu/hd_font.h"

const hd_glyph_t *hd_font_glyph(const hd_font_t *f, uint32_t cp)
{
    size_t lo = 0, hi;
    if (!f || !f->ranges) return NULL;
    hi = f->nranges;
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        const hd_font_range_t *r = &f->ranges[mid];
        if (cp < r->first) hi = mid;
        else if (cp - r->first >= r->count) lo = mid + 1;
        else return &f->glyphs[r->glyph + (cp - r->first)];
    }
    return NULL;
}

const hd_glyph_t *hd_font_glyph_or_fallback(const hd_font_t *f, uint32_t cp)
{
    const hd_glyph_t *g = hd_font_glyph(f, cp);
    return g ? g : (f && f->fallback ? hd_font_glyph(f, f->fallback) : NULL);
}

int hd_glyph_pixel(const hd_font_t *f, const hd_glyph_t *g, unsigned x, unsigned y)
{
    const uint8_t *b;
    if (!f || !g || x >= g->w || y >= g->h) return 0;
    b = f->bitmap + g->bits;
    if (f->flags & HD_FONT_COLS_LSB)
        return (b[x * ((g->h + 7u) / 8u) + y / 8u] >> (y % 8u)) & 1;
    return (b[y * ((g->w + 7u) / 8u) + x / 8u] >> (7u - x % 8u)) & 1;
}

const hd_font_t *hd_font_by_size(hd_font_size_t size)
{
    switch (size) {
    case HD_FONT_7: return &hd_font_5x7;
    case HD_FONT_8: return &hd_font_latin8;
    case HD_FONT_12: return &hd_font_arabic12;
    case HD_FONT_16: return &hd_font_unifont16;
    default: return NULL;
    }
}
