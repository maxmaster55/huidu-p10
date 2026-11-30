/* Text -> 1-bpp bitmap -> Huidu program file (HC/HP/HA/text item), no malloc.
 * The card receives pixels, not characters, so this library renders the
 * text itself (UTF-8, Arabic shaping, bidi: hd_render.h; fonts: hd_font.h).
 * Layout: docs/PROTOCOL.md section 7. Single colour only. */
#ifndef HUIDU_HD_TEXT_H
#define HUIDU_HD_TEXT_H

#include "huidu/hd_proto.h"
#include "huidu/hd_canvas.h"
#include "huidu/hd_render.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- legacy 5x7 helpers (ASCII; kept for compatibility) ---------------- */

const uint8_t *hd_font5x7_glyph(char c); /* 5 column bytes, bit0 = top */
/* Draw text with the top-left at (x,y) in the 5x7 font; each font pixel
 * becomes scale x scale. Same as hd_text_draw_ex(c, &hd_font_5x7, ...) LTR. */
void hd_canvas_text(hd_canvas_t *c, int x, int y, const char *s, unsigned scale);
/* Pixel width of s in the 5x7 font at the given scale (0 for the empty string). */
unsigned hd_text_width(const char *s, unsigned scale);

/* ---- program file ----------------------------------------------------- */

#define HD_FX_STATIC 0
#define HD_FX_MOVE_LEFT 1
#define HD_FX_MARQUEE_LEFT 202 /* continuous scroll left, column-major bitmap */
#define HD_FX_AUTO 255         /* static if the text fits, else marquee */

/* Fixed layout sizes for one program / one area / one text item / one page. */
#define HD_FILE_OVERHEAD 169u  /* HC 31 + HP 68 + HA 41 + item 29 */

typedef struct {
    uint16_t x, y, w, h;      /* area on the screen, pixels */
    uint8_t effect;           /* HD_FX_* (HD_FX_MARQUEE_LEFT => column-major) */
    uint16_t speed;           /* default 10 (smaller = faster, INFERRED) */
    uint8_t hold_s;           /* hold time in seconds (0 = no hold) */
    uint8_t uuid[16];         /* program id, any value */
    const uint8_t *bitmap;    /* page bitmap as sent; may already sit at its final place in out */
    size_t bitmap_len;
    uint16_t bitmap_w;        /* row-major: page width px; column-major: columns */
    uint8_t column_major;
} hd_program_t;

/* Build the screen file (one program, one area, one text item, one page).
 * If p->bitmap == out + HD_FILE_OVERHEAD the copy is skipped (in-place).
 * Returns file length or <0. */
int hd_build_program(uint8_t *out, size_t cap, const hd_program_t *p);

typedef struct {
    uint16_t screen_w, screen_h;  /* whole card, pixels (from discovery or known layout) */
    uint16_t x, y, w, h;          /* area; w == 0 => whole screen */
    uint8_t scale;                /* font scale; 0 => largest that fits the area height */
    const hd_font_t *font;        /* NULL => auto: the 5x7 if it covers the text (legacy look),
                                     else font_size / hd_font_fit for the area height */
    uint8_t font_size;            /* hd_font_size_t used when font == NULL and the text needs more
                                     than ASCII; HD_FONT_AUTO = best fit */
    uint8_t dir;                  /* hd_dir_t base direction, default HD_DIR_AUTO */
    uint8_t marks;                /* HD_MARKS_*, default HD_MARKS_DROP */
    uint8_t effect;               /* HD_FX_*, default HD_FX_AUTO (use hd_text_opts_default) */
    uint16_t speed;
    uint8_t hold_s;
    uint16_t file_id;
    uint8_t uuid[16];
} hd_text_opts_t;

void hd_text_opts_default(hd_text_opts_t *o, uint16_t screen_w, uint16_t screen_h);

/* Render `text` (UTF-8) and build the complete program file into out (rendered in
 * place: no extra buffer). Returns file length or <0 (HD_ERR_BUF if cap too small). */
int hd_text_build_file(uint8_t *out, size_t cap, const hd_text_opts_t *o, const char *text);

#ifdef __cplusplus
}
#endif
#endif
