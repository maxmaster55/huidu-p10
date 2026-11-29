/* Unicode text rendering onto a 1-bpp hd_canvas_t: UTF-8 decoding, Arabic
 * shaping (contextual forms, lam-alef, harakat, tatweel), a simplified
 * bidi pass (RTL/LTR mixing) and glyph drawing with any hd_font_t.
 *
 * No malloc: every call works in a stack buffer of HD_TEXT_MAX_CHARS
 * codepoints (about 6 bytes of stack per codepoint). Longer strings return
 * HD_ERR_BUF; override the limit with -DHD_TEXT_MAX_CHARS=n.
 *
 * The bidi pass is a simplified UAX #9 (rules W1-W7, N1-N2, I1-I2, L1-L4
 * for one line): no explicit embeddings/overrides/isolates (LRE, RLO, LRI,
 * ... are ignored), one paragraph. See README "Arabic, RTL and fonts". */
#ifndef HUIDU_HD_RENDER_H
#define HUIDU_HD_RENDER_H

#include "huidu/hd_canvas.h"
#include "huidu/hd_font.h"
#include "huidu/hd_transport.h" /* HD_OK, HD_ERR_* */

#ifdef __cplusplus
extern "C" {
#endif

#ifndef HD_TEXT_MAX_CHARS
#define HD_TEXT_MAX_CHARS 160
#endif

/* len value meaning "up to the terminating NUL". */
#define HD_TEXT_NUL ((size_t)-1)

/* Base (paragraph) direction. AUTO = first strong character (Latin -> LTR,
 * Arabic/Hebrew -> RTL), LTR when the text has none. */
typedef enum { HD_DIR_AUTO = 0, HD_DIR_LTR = 1, HD_DIR_RTL = 2 } hd_dir_t;

/* Arabic tashkeel/harakat (U+064B..U+065F, U+0670, ...) handling. */
#define HD_MARKS_DROP 0 /* removed before layout (default: P10 lines are too short for them) */
#define HD_MARKS_DRAW 1 /* drawn zero-width, centred over the previous letter */

typedef struct {
    hd_dir_t dir;   /* base direction, default HD_DIR_AUTO */
    uint8_t scale;  /* integer pixel scale, 0 or 1 = native */
    uint8_t marks;  /* HD_MARKS_*, default HD_MARKS_DROP */
    uint8_t x_pct;  /* horizontal squeeze, 100 = native, 70 = 30% narrower; 0 = 100 */
} hd_text_style_t;

void hd_text_style_default(hd_text_style_t *s);

/* Size of the shaped, reordered line: w = pen width (ink of the last glyph,
 * without its trailing side bearing), h = font height. Both scaled.
 * Returns HD_OK, HD_ERR_ARG or HD_ERR_BUF (more than HD_TEXT_MAX_CHARS). */
int hd_text_measure(const hd_font_t *f, const char *utf8, hd_dir_t dir, int *w, int *h);

/* Draw the line with its top-left corner at (x, y), in visual order (RTL
 * text still starts at x; right-align with hd_text_measure). Pixels outside
 * the canvas are clipped. Returns the width (as hd_text_measure) or <0. */
int hd_text_draw(hd_canvas_t *c, const hd_font_t *f, const char *utf8, int x, int y, hd_dir_t dir);

/* Same with a style and an explicit byte length (HD_TEXT_NUL = strlen).
 * style NULL = defaults. */
int hd_text_measure_ex(const hd_font_t *f, const char *utf8, size_t len, const hd_text_style_t *style,
                       int *w, int *h);
int hd_text_draw_ex(hd_canvas_t *c, const hd_font_t *f, const char *utf8, size_t len, int x, int y,
                    const hd_text_style_t *style);

/* Resolved base direction of utf8 (HD_DIR_LTR or HD_DIR_RTL): the first
 * strong character decides. Use it to keep wrapped lines of one paragraph
 * in the same direction. */
hd_dir_t hd_text_base_dir(const char *utf8, size_t len);

/* ---- building blocks (exposed for tests and custom layout) ------------- */

/* Decode one codepoint from s[0..len). Returns the bytes consumed (>= 1
 * when len > 0, 0 when len == 0) and stores the codepoint in *cp.
 * Malformed input (bad lead/continuation byte, overlong form, surrogate,
 * > U+10FFFF, truncated sequence) yields U+FFFD and consumes the maximal
 * valid prefix (at least 1 byte), per the Unicode "substitution of
 * maximal subparts" practice. Never reads past s + len. */
size_t hd_utf8_decode(const char *s, size_t len, uint32_t *cp);

/* Decode a whole string; len HD_TEXT_NUL = strlen. Returns the number of
 * codepoints, or HD_ERR_BUF if more than cap (out may be NULL to count). */
int hd_utf8_to_cps(const char *s, size_t len, uint32_t *out, size_t cap);

/* Arabic shaping in logical order, in place: letters become their
 * Presentation Forms-B (and a few Forms-A for Persian/Urdu letters)
 * contextual forms, lam + alef becomes one ligature, marks are dropped or
 * kept per `marks`. Returns the new count (<= n). */
size_t hd_arabic_shape(uint32_t *cps, size_t n, unsigned marks);

/* Bidi: reorder n logical codepoints into visual (left-to-right) order in
 * place and mirror brackets in RTL runs. levels (n bytes) is scratch.
 * Returns the resolved base direction. */
hd_dir_t hd_bidi_reorder(uint32_t *cps, uint8_t *levels, size_t n, hd_dir_t dir);

#ifdef __cplusplus
}
#endif
#endif
