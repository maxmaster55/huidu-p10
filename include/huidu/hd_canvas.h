/* 1-bpp canvas in a caller buffer (page bitmaps of docs/PROTOCOL.md 7.5). */
#ifndef HUIDU_HD_CANVAS_H
#define HUIDU_HD_CANVAS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Row-major (page bitmap): stride = w/8 bytes per row, MSB = leftmost pixel.
 * Column-major (continuous scroll): stride = h/8 bytes per column, MSB = top pixel. */
typedef struct {
    uint8_t *bits;
    uint16_t w, h;
    uint16_t stride;
    uint8_t column_major;
} hd_canvas_t;

/* Clears the bitmap. Row-major needs w % 8 == 0, column-major h % 8 == 0. */
int hd_canvas_init(hd_canvas_t *c, uint8_t *bits, size_t cap, uint16_t w, uint16_t h, int column_major);
/* Light one pixel; out-of-range coordinates are ignored. */
void hd_canvas_set(hd_canvas_t *c, int x, int y);

#ifdef __cplusplus
}
#endif
#endif
