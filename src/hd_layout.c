#include "huidu/hd_layout.h"

#include <string.h>

/* ---- text renderer binding ------------------------------------------------
 * Single place that talks to the glyph renderer. Today: the built-in ASCII 5x7
 * font (non-ASCII code points draw as '?'). When text-intl's hd_render.h lands
 * these three functions forward to hd_text_measure()/hd_text_draw(). */

static unsigned lay_height(const hd_font_t *font, unsigned scale)
{
    (void)font;
    return 7u * scale;
}

static unsigned utf8_len_cp(const char *s)
{
    unsigned n = 0;
    for (; *s; s++)
        if (((unsigned char)*s & 0xC0u) != 0x80u) n++;
    return n;
}

static unsigned lay_width(const hd_font_t *font, const char *utf8, unsigned scale, hd_layout_dir_t dir)
{
    unsigned n = utf8_len_cp(utf8);
    (void)font; (void)dir;
    return n ? (n * 6u - 1u) * scale : 0u;
}

static void lay_draw(hd_canvas_t *cv, const hd_font_t *font, int x, int y, const char *utf8, unsigned scale,
                     hd_layout_dir_t dir)
{
    char one[2] = {0, 0};
    (void)font; (void)dir;
    for (; *utf8; utf8++) {
        if (((unsigned char)*utf8 & 0xC0u) == 0x80u) continue;     /* continuation byte */
        one[0] = ((unsigned char)*utf8 < 0x80u) ? *utf8 : '?';
        hd_canvas_text(cv, x, y, one, scale);
        x += (int)(6u * scale);
    }
}

/* First strong character decides: Hebrew/Arabic blocks -> RTL, Latin letters -> LTR. */
static hd_layout_dir_t detect_dir(const char *s)
{
    for (; *s; ) {
        unsigned char c = (unsigned char)*s;
        uint32_t cp;
        if (c < 0x80u) {
            if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) return HD_DIR_LTR;
            s++; continue;
        }
        if ((c & 0xE0u) == 0xC0u && s[1]) { cp = ((uint32_t)(c & 0x1Fu) << 6) | ((unsigned char)s[1] & 0x3Fu); s += 2; }
        else if ((c & 0xF0u) == 0xE0u && s[1] && s[2]) {
            cp = ((uint32_t)(c & 0x0Fu) << 12) | (((unsigned char)s[1] & 0x3Fu) << 6) | ((unsigned char)s[2] & 0x3Fu);
            s += 3;
        } else { s++; continue; }
        if ((cp >= 0x0590 && cp <= 0x08FF) || (cp >= 0xFB1D && cp <= 0xFDFF) || (cp >= 0xFE70 && cp <= 0xFEFF))
            return HD_DIR_RTL;
        if (cp >= 0xC0 && cp < 0x0590) return HD_DIR_LTR;
    }
    return HD_DIR_LTR;
}

/* ---- big-endian helpers ---------------------------------------------------- */

static void put16(uint8_t *p, unsigned v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void put32(uint8_t *p, uint32_t v) { put16(p, v >> 16); put16(p + 2, v & 0xFFFFu); }
static unsigned round_up(unsigned v, unsigned m) { return (v + m - 1) / m * m; }

/* ---- segment constructors ------------------------------------------------------- */

static hd_segment_t seg_base(hd_seg_type_t t, uint16_t x, uint16_t y, uint16_t w, uint16_t h, const char *text)
{
    hd_segment_t s;
    memset(&s, 0, sizeof s);
    s.type = t; s.x = x; s.y = y; s.w = w; s.h = h; s.text = text;
    return s;
}

hd_segment_t hd_seg_fixed(uint16_t x, uint16_t y, uint16_t w, uint16_t h, const char *text)
{
    return seg_base(HD_SEG_FIXED, x, y, w, h, text);
}

hd_segment_t hd_seg_scroll(uint16_t x, uint16_t y, uint16_t w, uint16_t h, const char *text)
{
    return seg_base(HD_SEG_SCROLL, x, y, w, h, text);
}

hd_segment_t hd_seg_live(uint16_t x, uint16_t y, uint16_t w, uint16_t h, const char *tmpl, char *buf,
                         uint16_t buf_cap)
{
    hd_segment_t s = seg_base(HD_SEG_LIVE, x, y, w, h, tmpl);
    s.buf = buf; s.buf_cap = buf_cap;
    return s;
}

hd_value_t hd_value_int(long v) { hd_value_t r; memset(&r, 0, sizeof r); r.kind = HD_VAL_INT; r.i = v; return r; }
hd_value_t hd_value_float(double v) { hd_value_t r; memset(&r, 0, sizeof r); r.kind = HD_VAL_FLOAT; r.f = v; return r; }
hd_value_t hd_value_str(const char *s) { hd_value_t r; memset(&r, 0, sizeof r); r.kind = HD_VAL_STR; r.s = s; return r; }

/* ---- value formatting --------------------------------------------------------------
 * Text is produced through a sink that either compares against the current
 * buffer (change detection without a second buffer) or writes it. */

typedef struct {
    char *buf; size_t cap, pos;
    int write;       /* 0 = compare only, 1 = write */
    int differs, overflow;
} sink_t;

static void sink_put(sink_t *s, const char *p, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++, s->pos++) {
        if (s->pos + 1 >= s->cap) { s->overflow = 1; continue; }
        if (s->write) s->buf[s->pos] = p[i];
        else if (s->buf[s->pos] != p[i]) s->differs = 1;
    }
}

static void sink_done(sink_t *s)
{
    if (s->overflow) return;
    if (s->write) s->buf[s->pos] = 0;
    else if (s->buf[s->pos] != 0) s->differs = 1;
}

static void sink_pad(sink_t *s, char c, unsigned n)
{
    while (n--) sink_put(s, &c, 1);
}

/* Number text for magnitude `mag` already scaled by 10^decimals. */
static size_t fmt_number(char *o, int neg, unsigned long long mag, unsigned decimals, unsigned width, int zero)
{
    char rev[48];
    size_t n = 0, len = 0;
    unsigned d = 0;
    do {
        rev[n++] = (char)('0' + mag % 10u);
        mag /= 10u;
        d++;
        if (d == decimals) rev[n++] = '.';
    } while (mag || d <= decimals);
    /* d <= decimals keeps leading zeros ("0.05") */
    if (neg) rev[n++] = '-';
    if (zero && width > n) {
        size_t sign = neg ? 1 : 0;           /* sign stays in front of the zeros */
        char sc = neg ? rev[--n] : 0;
        while (n + sign < width) rev[n++] = '0';
        if (neg) rev[n++] = sc;
    }
    while (n) o[len++] = rev[--n];
    o[len] = 0;
    return len;
}

static void emit_number(sink_t *s, const hd_segment_t *g, const hd_value_t *v)
{
    char t[48];
    size_t n;
    unsigned decimals = g->vdecimals > 6 ? 6u : g->vdecimals, k;
    if (v->kind == HD_VAL_INT) {
        n = fmt_number(t, v->i < 0, v->i < 0 ? 0ULL - (unsigned long long)v->i : (unsigned long long)v->i, 0, g->vwidth,
                       g->vflags & HD_VF_ZERO);
    } else {
        double f = v->f, scale = 1.0;
        int neg = f < 0;
        if (neg) f = -f;
        for (k = 0; k < decimals; k++) scale *= 10.0;
        f = f * scale + 0.5;
        if (f != f || f > 1e18) { sink_put(s, "--", 2); return; }
        n = fmt_number(t, neg && f >= 1.0, (unsigned long long)f, decimals, g->vwidth, g->vflags & HD_VF_ZERO);
    }
    if (g->vwidth > n && !(g->vflags & HD_VF_ZERO)) sink_pad(s, ' ', g->vwidth - (unsigned)n);
    for (k = 0; k < n; k++) {
        if ((g->vflags & HD_VF_ARABIC_DIGITS) && t[k] >= '0' && t[k] <= '9') {
            char u[2];
            u[0] = (char)0xD9; u[1] = (char)(0xA0 + (t[k] - '0'));
            sink_put(s, u, 2);
        } else {
            sink_put(s, &t[k], 1);
        }
    }
}

/* template with the value substituted at the first "{}" */
static void gen_live(sink_t *s, const hd_segment_t *g, const hd_value_t *v)
{
    const char *tm = g->text, *slot = strstr(tm, "{}");
    if (!slot) { sink_put(s, tm, strlen(tm)); return; }
    sink_put(s, tm, (size_t)(slot - tm));
    switch (v->kind) {
    case HD_VAL_INT: case HD_VAL_FLOAT: emit_number(s, g, v); break;
    case HD_VAL_STR: {
        size_t n = v->s ? strlen(v->s) : 0;
        sink_put(s, v->s, n);
        if (g->vwidth > utf8_len_cp(v->s ? v->s : "")) sink_pad(s, ' ', g->vwidth - utf8_len_cp(v->s ? v->s : ""));
        break;
    }
    default: sink_put(s, "--", 2); break;
    }
    sink_put(s, slot + 2, strlen(slot + 2));
}

static int sink_commit(sink_t *s, void (*gen)(sink_t *, const void *), const void *arg)
{
    s->write = 0; s->pos = 0; s->differs = 0; s->overflow = 0;
    gen(s, arg);
    sink_done(s);
    if (s->overflow) return HD_ERR_BUF;
    if (!s->differs) return 0;
    s->write = 1; s->pos = 0; s->overflow = 0;
    gen(s, arg);
    sink_done(s);
    return 1;
}

typedef struct { const hd_segment_t *g; const hd_value_t *v; } live_arg_t;
static void gen_live_cb(sink_t *s, const void *a)
{
    const live_arg_t *la = a;
    gen_live(s, la->g, la->v);
}
static void gen_text_cb(sink_t *s, const void *a) { sink_put(s, (const char *)a, strlen((const char *)a)); }

static int seg_owned(const hd_layout_t *l, const hd_segment_t *s)
{
    return l && s && s >= l->seg && s < l->seg + l->n;
}

int hd_layout_set_value(hd_layout_t *l, hd_segment_t *seg, hd_value_t v)
{
    sink_t s;
    live_arg_t a;
    int r;
    if (!seg_owned(l, seg) || seg->type != HD_SEG_LIVE || !seg->buf) return HD_ERR_ARG;
    s.buf = seg->buf; s.cap = seg->buf_cap;
    a.g = seg; a.v = &v;
    r = sink_commit(&s, gen_live_cb, &a);
    if (r > 0) seg->dirty = 1;
    return r;
}

int hd_layout_set_int(hd_layout_t *l, hd_segment_t *seg, long v) { return hd_layout_set_value(l, seg, hd_value_int(v)); }
int hd_layout_set_float(hd_layout_t *l, hd_segment_t *seg, double v) { return hd_layout_set_value(l, seg, hd_value_float(v)); }
int hd_layout_set_str(hd_layout_t *l, hd_segment_t *seg, const char *s) { return hd_layout_set_value(l, seg, hd_value_str(s)); }

int hd_layout_set_text(hd_layout_t *l, hd_segment_t *seg, const char *utf8)
{
    sink_t s;
    int r;
    if (!seg_owned(l, seg) || seg->type == HD_SEG_LIVE || !seg->buf || !utf8) return HD_ERR_ARG;
    s.buf = seg->buf; s.cap = seg->buf_cap;
    r = sink_commit(&s, gen_text_cb, utf8);
    if (r > 0) seg->dirty = 1;
    return r;
}

/* ---- geometry ------------------------------------------------------------------------ */

static const char *seg_str(const hd_segment_t *g)
{
    return (g->type == HD_SEG_LIVE || g->buf) ? g->buf : g->text;
}

static hd_layout_dir_t seg_dir(const hd_segment_t *g)
{
    if (g->dir == HD_DIR_LTR || g->dir == HD_DIR_RTL) return (hd_layout_dir_t)g->dir;
    return detect_dir(g->type == HD_SEG_LIVE ? g->text : seg_str(g));
}

/* Largest scale in [h/7 .. 1] at which `s` fits `aw`; 1 if none. */
static unsigned fit_scale(const hd_segment_t *g, const char *s, hd_layout_dir_t dir)
{
    unsigned sc = g->h / 7u;
    for (; sc > 1; sc--)
        if (lay_width(g->font, s, sc, dir) <= g->w) return sc;
    return 1;
}

/* LIVE auto scale: fit the template with the value slot filled by '0' x vwidth (default 4). */
static unsigned live_scale(const hd_segment_t *g, hd_layout_dir_t dir)
{
    char tmp[96];
    const char *slot = strstr(g->text, "{}");
    size_t pre = slot ? (size_t)(slot - g->text) : strlen(g->text), vw = g->vwidth ? g->vwidth : 4u;
    size_t suf = slot ? strlen(slot + 2) : 0;
    if (pre + vw + suf >= sizeof tmp) return 1;
    memcpy(tmp, g->text, pre);
    memset(tmp + pre, '0', vw);
    if (suf) memcpy(tmp + pre + vw, slot + 2, suf);
    tmp[pre + vw + suf] = 0;
    return fit_scale(g, tmp, dir);
}

static unsigned seg_scale(const hd_segment_t *g, hd_layout_dir_t dir)
{
    if (g->font) return g->scale ? g->scale : 1u;
    if (g->scale) return g->scale;
    if (g->type == HD_SEG_SCROLL) return g->h / 7u ? g->h / 7u : 1u;
    if (g->type == HD_SEG_LIVE) return live_scale(g, dir);
    return fit_scale(g, seg_str(g), dir);
}

typedef struct {
    hd_layout_dir_t dir;
    unsigned scale, tw, th;
    unsigned bm_w;       /* page width (row-major) or column count (column-major) */
    size_t bm_len;
    int column_major;
    uint8_t fx;
} geo_t;

static void seg_geo(const hd_segment_t *g, geo_t *o)
{
    const char *s = seg_str(g);
    o->dir = seg_dir(g);
    o->scale = seg_scale(g, o->dir);
    o->tw = lay_width(g->font, s, o->scale, o->dir);
    o->th = lay_height(g->font, o->scale);
    if (g->type == HD_SEG_SCROLL) {
        o->column_major = 1;
        o->bm_w = o->tw + 1;
        o->bm_len = (size_t)round_up(g->h, 32) / 8 * o->bm_w;
        o->fx = g->scroll_right ? 203 : HD_FX_MARQUEE_LEFT;
    } else {
        o->column_major = 0;
        o->bm_w = round_up((unsigned)g->w + g->x % 32u, 32);
        o->bm_len = (size_t)o->bm_w / 8 * g->h;
        o->fx = g->blink ? HD_FX_FLICKER : g->effect;
    }
}

/* ---- validation ------------------------------------------------------------------------ */

static int fail(hd_layout_t *l, int idx, const char *msg)
{
    l->err_seg = idx; l->err_msg = msg;
    return HD_ERR_ARG;
}

int hd_layout_validate(hd_layout_t *l)
{
    size_t i, j;
    if (!l || !l->seg) return HD_ERR_ARG;
    l->err_seg = -1; l->err_msg = NULL;
    if (l->n == 0 || l->n > HD_LAYOUT_MAX_SEGS) return fail(l, -1, "segment count must be 1..HD_LAYOUT_MAX_SEGS");
    if (!l->screen_w || !l->screen_h) return fail(l, -1, "screen size is zero");
    for (i = 0; i < l->n; i++) {
        const hd_segment_t *g = &l->seg[i];
        geo_t geo;
        if (g->type > HD_SEG_LIVE) return fail(l, (int)i, "unknown segment type");
        if (!g->w || !g->h) return fail(l, (int)i, "empty area");
        if ((unsigned)g->x + g->w > l->screen_w || (unsigned)g->y + g->h > l->screen_h)
            return fail(l, (int)i, "area outside the screen");
        for (j = 0; j < i; j++) {
            const hd_segment_t *o = &l->seg[j];
            if (g->x < o->x + o->w && o->x < g->x + g->w && g->y < o->y + o->h && o->y < g->y + g->h)
                return fail(l, (int)i, "area overlaps an earlier area");
        }
        if (!g->text) return fail(l, (int)i, "text is NULL");
        if (g->align > HD_ALIGN_RIGHT || g->dir > HD_DIR_RTL) return fail(l, (int)i, "bad align/dir");
        if (g->vdecimals > 6) return fail(l, (int)i, "vdecimals > 6");
        if (g->type != HD_SEG_SCROLL && (g->effect == HD_FX_MARQUEE_LEFT || g->effect == 203))
            return fail(l, (int)i, "marquee effect only via HD_SEG_SCROLL");
        if (g->type == HD_SEG_LIVE) {
            if (!g->buf || g->buf_cap < 4) return fail(l, (int)i, "LIVE needs buf (cap >= 4)");
            if (!strstr(g->text, "{}")) return fail(l, (int)i, "LIVE template has no \"{}\" slot");
        } else if (g->buf) {
            if (strlen(g->text) + 1 > g->buf_cap) return fail(l, (int)i, "text longer than buf");
        }
        if (g->font == NULL && g->scale && 7u * g->scale > g->h) return fail(l, (int)i, "font taller than area");
        if (g->font == NULL && !g->scale && g->h < 7) return fail(l, (int)i, "area shorter than the 7 px font");
        seg_geo(g, &geo);
        if (geo.th > g->h) return fail(l, (int)i, "font taller than area");
        if (g->type == HD_SEG_FIXED && geo.tw > g->w) return fail(l, (int)i, "fixed text wider than area (use SCROLL)");
    }
    return HD_OK;
}

static void format_initial(hd_layout_t *l)
{
    size_t i;
    for (i = 0; i < l->n; i++) {
        hd_segment_t *g = &l->seg[i];
        sink_t s;
        if (g->type == HD_SEG_LIVE && g->buf && g->text && g->buf_cap) {
            live_arg_t a;
            hd_value_t none;
            memset(&none, 0, sizeof none);
            a.g = g; a.v = &none;
            g->buf[0] = 0;
            s.buf = g->buf; s.cap = g->buf_cap;
            (void)sink_commit(&s, gen_live_cb, &a);
        } else if (g->type != HD_SEG_LIVE && g->buf && g->text && g->buf_cap) {
            g->buf[0] = 0;
            s.buf = g->buf; s.cap = g->buf_cap;
            (void)sink_commit(&s, gen_text_cb, g->text);
        }
        g->dirty = 1;
    }
}

int hd_layout_init(hd_layout_t *l, uint16_t screen_w, uint16_t screen_h, hd_segment_t *segs, size_t n,
                   uint8_t *work, size_t work_cap)
{
    if (!l || !segs) return HD_ERR_ARG;
    memset(l, 0, sizeof *l);
    l->seg = segs; l->n = n; l->screen_w = screen_w; l->screen_h = screen_h;
    l->work = work; l->work_cap = work_cap;
    l->min_interval_ms = HD_LAYOUT_DEFAULT_INTERVAL_MS;
    l->err_seg = -1;
    if (n > HD_LAYOUT_MAX_SEGS) return fail(l, -1, "segment count must be 1..HD_LAYOUT_MAX_SEGS");
    format_initial(l);
    return hd_layout_validate(l);
}

/* ---- render ------------------------------------------------------------------------------ */

#define HC_LEN 31u
#define AREA_FIXED 70u        /* HA 37 + item offset 4 + text item 29 */

static int last_lit(const hd_canvas_t *c)
{
    int best = -1;
    unsigned x, b, y;
    if (c->column_major) {
        for (x = 0; x < c->w; x++)
            for (b = 0; b < c->stride; b++)
                if (c->bits[(size_t)x * c->stride + b]) { best = (int)x; break; }
    } else {
        for (y = 0; y < c->h; y++)
            for (x = 0; x < c->w; x++)
                if ((c->bits[(size_t)y * c->stride + x / 8] >> (7 - x % 8)) & 1u && (int)x > best) best = (int)x;
    }
    return best;
}

int hd_layout_render(hd_layout_t *l, uint8_t *out, size_t cap)
{
    geo_t geo[HD_LAYOUT_MAX_SEGS];
    size_t i, total, area_off, hp_len;
    uint8_t *hp;
    int r = hd_layout_validate(l);
    if (r != HD_OK) return r;
    if (!out) return HD_ERR_ARG;

    hp_len = 60u + 8u * l->n;
    total = HC_LEN + hp_len;
    for (i = 0; i < l->n; i++) {
        seg_geo(&l->seg[i], &geo[i]);
        total += AREA_FIXED + geo[i].bm_len;
    }
    if (cap < total) return HD_ERR_BUF;
    memset(out, 0, total);

    /* HC: screen file with one program at offset 31 */
    out[0] = 'H'; out[1] = 'C'; out[2] = 27; put16(out + 3, 1); put32(out + 5, 0xFFFFFFFFu);
    put16(out + 9, 3); put32(out + 27, HC_LEN);
    /* HP: program, 59 B header + 1 B no-border + area offset table + FFFFFFFF table */
    hp = out + HC_LEN;
    hp[0] = 'H'; hp[1] = 'P'; put16(hp + 2, 59); hp[4] = (uint8_t)l->n;
    hp[9] = 0x01; hp[10] = 0x51; hp[11] = 0x7F;                 /* 0 .. 86399 s */
    hp[14] = 0x02; hp[15] = 0x58;                               /* duration 600 s */
    hp[16] = 0x7F;                                              /* every day */
    memcpy(hp + 34, l->uuid, 16);
    hp[50] = 0xFF;
    hp[59] = 0;
    area_off = hp_len;
    for (i = 0; i < l->n; i++) {
        const hd_segment_t *g = &l->seg[i];
        const geo_t *o = &geo[i];
        uint8_t *ha = hp + area_off, *it = ha + 41, *bm = it + 29;
        hd_canvas_t cv;
        unsigned shift = g->x % 32u, off, content;
        int ty = (int)(g->h - o->th) / 2, last;
        hd_layout_dir_t dir = o->dir;
        int rtl = dir == HD_DIR_RTL;

        put32(hp + 60 + 4 * i, (uint32_t)area_off);
        put32(hp + 60 + 4 * l->n + 4 * i, 0xFFFFFFFFu);
        ha[0] = 'H'; ha[1] = 'A'; put16(ha + 2, 37);
        put16(ha + 4, g->x); put16(ha + 6, g->y); put16(ha + 8, g->w); put16(ha + 10, g->h);
        put16(ha + 12, 1);
        put32(ha + 37, 41);

        if (o->column_major)
            r = hd_canvas_init(&cv, bm, o->bm_len, (uint16_t)o->bm_w, (uint16_t)round_up(g->h, 32), 1);
        else
            r = hd_canvas_init(&cv, bm, o->bm_len, (uint16_t)o->bm_w, g->h, 0);
        if (r != HD_OK) return r;

        if (o->column_major) {
            lay_draw(&cv, g->font, 0, ty, seg_str(g), o->scale, dir);
        } else {
            unsigned align = g->align == HD_ALIGN_START ? (rtl ? HD_ALIGN_RIGHT : HD_ALIGN_LEFT) : g->align;
            off = 0;
            if (o->tw < g->w) off = align == HD_ALIGN_CENTER ? (g->w - o->tw) / 2 : align == HD_ALIGN_RIGHT ? g->w - o->tw : 0;
            lay_draw(&cv, g->font, (int)(shift + off), ty, seg_str(g), o->scale, dir);
        }
        last = last_lit(&cv);
        content = last < 0 ? 0u : (unsigned)last;
        if (o->column_major) {
            content = (unsigned)(last < 0 ? 0 : last + 4);
            if (content > o->bm_w) content = o->bm_w;
        }
        put16(it, 22); it[2] = 0x30; put16(it + 3, 1);
        put16(it + 5, (g->type == HD_SEG_SCROLL && g->loops) ? g->loops : 1u);
        it[7] = 0; it[8] = 1; put16(it + 9, 0xFFFF);
        put32(it + 11, (uint32_t)o->bm_len); put32(it + 15, 29);
        it[19] = 0; put16(it + 20, content);
        it[22] = o->fx; it[23] = 201;
        put16(it + 24, g->speed ? g->speed : 10u);
        it[26] = g->hold_s ? g->hold_s : 3;
        put16(it + 27, 0);
        area_off += AREA_FIXED + o->bm_len;
    }
    return (int)total;
}

/* ---- push ------------------------------------------------------------------------------------- */

int hd_layout_pending(const hd_layout_t *l)
{
    size_t i;
    if (!l) return 0;
    for (i = 0; i < l->n; i++)
        if (l->seg[i].dirty) return 1;
    return 0;
}

uint32_t hd_layout_wait_ms(const hd_layout_t *l, uint32_t now_ms)
{
    uint32_t el;
    if (!hd_layout_pending(l) || !l->uploaded) return 0;
    el = now_ms - l->last_try_ms;
    return el >= l->min_interval_ms ? 0 : l->min_interval_ms - el;
}

static int do_push(hd_layout_t *l, hd_client_t *c, int force)
{
    uint32_t now;
    int n, r;
    size_t i;
    if (!l || !c || !c->t.now_ms || !l->work) return HD_ERR_ARG;
    now = c->t.now_ms(c->t.ctx);
    if (!force && (!hd_layout_pending(l) || hd_layout_wait_ms(l, now))) return 0;
    n = hd_layout_render(l, l->work, l->work_cap);
    if (n < 0) return n;
    l->uploaded = 1; l->last_try_ms = now;
    l->file_id++;
    r = hd_upload_file(c, l->file_id, l->work, (size_t)n);
    if (r != HD_OK) return r;
    for (i = 0; i < l->n; i++) l->seg[i].dirty = 0;
    l->uploads++; l->last_file_len = (size_t)n;
    return 1;
}

int hd_layout_push(hd_layout_t *l, hd_client_t *c) { return do_push(l, c, 0); }
int hd_layout_push_force(hd_layout_t *l, hd_client_t *c) { return do_push(l, c, 1); }

void hd_layout_wire_cost(size_t len, unsigned *frames, size_t *bytes)
{
    size_t chunks = (len + HD_CHUNK_SIZE - 1) / HD_CHUNK_SIZE;
    if (frames) *frames = (unsigned)(chunks + 2);
    if (bytes) *bytes = (HD_REQ_OVERHEAD + 5) + chunks * (HD_REQ_OVERHEAD + 5) + len + (HD_REQ_OVERHEAD + 3);
}
