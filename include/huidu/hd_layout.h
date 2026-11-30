/* Text-configuration layer: a screen = list of areas (segments), each FIXED text,
 * SCROLL (marquee) text or LIVE value (template + value slot). Renders the
 * whole screen to ONE program file (several areas) and uploads it on change.
 * No malloc: segments, text buffers and the work buffer are caller-owned.
 * Design, fast-path research and limits: docs/LAYOUT.md. HARDWARE-UNTESTED. */
#ifndef HUIDU_HD_LAYOUT_H
#define HUIDU_HD_LAYOUT_H

#include "huidu/hd_client.h"

#include "huidu/hd_render.h" /* hd_font_t, hd_dir_t (text-intl) */

#ifdef __cplusplus
extern "C" {
#endif

#define HD_LAYOUT_MAX_SEGS 8          /* areas per screen (also the render stack bound) */
#define HD_LAYOUT_DEFAULT_INTERVAL_MS 2000u

typedef enum { HD_SEG_FIXED = 0, HD_SEG_SCROLL = 1, HD_SEG_LIVE = 2 } hd_seg_type_t;
typedef enum { HD_ALIGN_START = 0, HD_ALIGN_LEFT, HD_ALIGN_CENTER, HD_ALIGN_RIGHT } hd_align_t;
/* START = left for LTR text, right for RTL text. Direction: hd_dir_t from hd_render.h. */

/* Value format flags (hd_segment_t.vflags) */
#define HD_VF_ZERO 0x01          /* pad numbers with '0' instead of ' ' */
#define HD_VF_ARABIC_DIGITS 0x02 /* digits 0-9 -> U+0660..U+0669 (needs a font with them) */

#define HD_FX_FLICKER 34         /* effect code used by .blink (PROTOCOL.md 7.7) */
/* HD-W2: item speed is a delay. ms per column = speed * 4 (speed 0 → 10). */
#define HD_SCROLL_MS_PER_SPEED 4u
static inline uint32_t hd_scroll_step_ms(uint16_t speed)
{ return (uint32_t)(speed ? speed : 10u) * HD_SCROLL_MS_PER_SPEED; }
static inline uint32_t hd_scroll_offscreen_ms(uint16_t speed, int text_w)
{ int c = text_w > 0 ? text_w : 1; return (uint32_t)c * hd_scroll_step_ms(speed); }

typedef struct hd_segment {
    hd_seg_type_t type;
    uint16_t x, y, w, h;         /* area on the (chained) panel, pixels; areas must not overlap */
    const hd_font_t *font;       /* NULL = auto: 5x7 if it covers the text, else hd_font_fit() */
    uint8_t scale;               /* integer pixel scale; 0 = auto (see docs/LAYOUT.md) */
    uint8_t x_pct;               /* 70 = 30% narrower; 0 or 100 = native */
    const char *text;            /* FIXED/SCROLL: UTF-8 text; LIVE: template with one "{}" slot */
    char *buf;                   /* LIVE: required, receives the formatted text.
                                  * FIXED/SCROLL: optional; if set text is copied in and
                                  * hd_layout_set_text() works. */
    uint16_t buf_cap;
    uint8_t align;               /* hd_align_t (FIXED, LIVE) */
    uint8_t dir;                 /* hd_dir_t, default HD_DIR_AUTO */
    uint8_t marks;               /* HD_MARKS_DROP (default) / HD_MARKS_DRAW */
    uint8_t blink;               /* 1 = flicker effect (FIXED, LIVE) */
    uint8_t effect;              /* FIXED/LIVE: raw effect code, 0 static (not 202/203) */
    uint8_t scroll_right;        /* SCROLL: 1 = continuous right (203), else left (202) */
    uint16_t speed;              /* card speed units, 0 = 10 (smaller = faster, verified HD-W2) */
    uint16_t scroll_pad;         /* extra blank columns after the text (0 = none) */
    uint8_t loops;               /* SCROLL: play count per program cycle, 0 = 1 (INFERRED) */
    uint8_t hold_s;              /* hold time in seconds (0 = no hold) */
    uint8_t vwidth;              /* LIVE: min. number width (right aligned), 0 = natural */
    uint8_t vdecimals;           /* LIVE: decimals for floats (0..6) */
    uint8_t vflags;              /* HD_VF_* */
    /* private state */
    uint8_t dirty;
} hd_segment_t;

/* Convenience initialisers (return by value; set the remaining fields afterwards). */
hd_segment_t hd_seg_fixed(uint16_t x, uint16_t y, uint16_t w, uint16_t h, const char *text);
hd_segment_t hd_seg_scroll(uint16_t x, uint16_t y, uint16_t w, uint16_t h, const char *text);
hd_segment_t hd_seg_live(uint16_t x, uint16_t y, uint16_t w, uint16_t h, const char *tmpl,
                         char *buf, uint16_t buf_cap);

typedef enum { HD_VAL_NONE = 0, HD_VAL_INT, HD_VAL_FLOAT, HD_VAL_STR } hd_value_kind_t;
typedef struct {
    hd_value_kind_t kind;
    long i;
    double f;
    const char *s;
} hd_value_t;
hd_value_t hd_value_int(long v);
hd_value_t hd_value_float(double v);
hd_value_t hd_value_str(const char *s);

typedef struct {
    hd_segment_t *seg;
    size_t n;
    uint16_t screen_w, screen_h;
    uint8_t *work;               /* whole program file is built here */
    size_t work_cap;
    uint32_t min_interval_ms;    /* rate limit between uploads (default 2000) */
    uint16_t file_id;            /* incremented on every upload */
    uint8_t uuid[16];
    /* state */
    uint8_t uploaded;            /* at least one upload attempted */
    uint32_t last_try_ms;
    unsigned uploads;            /* successful uploads */
    size_t last_file_len;
    /* validation detail */
    int err_seg;                 /* index of the offending segment or -1 */
    const char *err_msg;
} hd_layout_t;

/* Takes the segment array, validates it (returns HD_OK or <0; details in
 * l->err_seg / l->err_msg), formats LIVE segments with "--" and marks all
 * segments dirty (first push uploads). */
int hd_layout_init(hd_layout_t *l, uint16_t screen_w, uint16_t screen_h, hd_segment_t *segs, size_t n,
                   uint8_t *work, size_t work_cap);
int hd_layout_validate(hd_layout_t *l);

/* ---- updates: only a real change marks the layout dirty --------------- */
/* LIVE segment: format `v` into the template. Returns 1 if the displayed text
 * changed, 0 if identical (nothing will be sent), <0 on error. */
int hd_layout_set_value(hd_layout_t *l, hd_segment_t *seg, hd_value_t v);
int hd_layout_set_int(hd_layout_t *l, hd_segment_t *seg, long v);
int hd_layout_set_float(hd_layout_t *l, hd_segment_t *seg, double v);
int hd_layout_set_str(hd_layout_t *l, hd_segment_t *seg, const char *s);
/* FIXED/SCROLL segment with a buf: replace the text (same return values). */
int hd_layout_set_text(hd_layout_t *l, hd_segment_t *seg, const char *utf8);

int hd_layout_pending(const hd_layout_t *l);   /* any segment changed since last upload */
/* ms until a pending update may be sent (0 = now, also when nothing pending). */
uint32_t hd_layout_wait_ms(const hd_layout_t *l, uint32_t now_ms);

/* Render the whole screen to a program file (no I/O). Returns length, or <0
 * (HD_ERR_BUF: out too small, HD_ERR_ARG: invalid layout). */
int hd_layout_render(hd_layout_t *l, uint8_t *out, size_t cap);

/* Send the screen if something changed and the rate limit allows it.
 * Returns 1 = uploaded, 0 = nothing sent (clean, or waiting for the rate
 * limit: the change stays pending), <0 = error (stays pending; retried after
 * the interval). `force` != 0 uploads even when clean / rate-limited. */
int hd_layout_push(hd_layout_t *l, hd_client_t *c);
int hd_layout_push_force(hd_layout_t *l, hd_client_t *c);

/* Size of the upload for a file of `len` bytes: frames and bytes on the wire
 * (requests only, 1000-byte chunks). */
void hd_layout_wire_cost(size_t len, unsigned *frames, size_t *bytes);

#ifdef __cplusplus
}
#endif
#endif
