#include "pacman_marquee.h"

#include "huidu/hd_text.h"

#include <string.h>

#define SPR 14
#define SPR_Y 1
#define DOT_Y 7

/* Same 14x13 sprites as pacman.c (bit13 = left pixel). */
static const uint16_t PAC_CLOSED[SPR] = {
    0x0ffc, 0x1ffe, 0x3fff, 0x3fff, 0x3fff, 0x3fff, 0x3fff,
    0x3fff, 0x3fff, 0x3fff, 0x3fff, 0x1ffe, 0x0ffc, 0x0000
};
static const uint16_t PAC_OPEN[SPR] = {
    0x0ffc, 0x1ff8, 0x3fe0, 0x3f80, 0x3e00, 0x3c00, 0x3800,
    0x3c00, 0x3e00, 0x3f80, 0x3fe0, 0x1ff8, 0x0ffc, 0x0000
};
static const uint16_t GHOST[SPR] = {
    0x0ffc, 0x1ffe, 0x3fff, 0x339f, 0x339f, 0x3fff, 0x3fff,
    0x3fff, 0x3fff, 0x3fff, 0x3bbb, 0x3333, 0x2222, 0x0000
};

static void blit(hd_canvas_t *c, int ox, int oy, const uint16_t *rows, int flip)
{
    int r, col;
    for (r = 0; r < SPR; r++) {
        uint16_t bits = rows[r];
        for (col = 0; col < SPR; col++) {
            unsigned on = flip ? (bits & (1u << col)) : (bits & (1u << (SPR - 1 - col)));
            if (on) hd_canvas_set(c, ox + col, oy + r);
        }
    }
}

static void dots(hd_canvas_t *c, int x)
{
    hd_canvas_set(c, x, DOT_Y);
    hd_canvas_set(c, x + 1, DOT_Y);
    hd_canvas_set(c, x, DOT_Y + 1);
    hd_canvas_set(c, x + 1, DOT_Y + 1);
}

int pm_marquee_build(uint8_t *out, size_t cap)
{
    hd_canvas_t cv;
    hd_program_t p;
    unsigned u;
    int r;

    if (!out) return HD_ERR_ARG;
    if (cap < HD_FILE_OVERHEAD + PM_MQ_BM) return HD_ERR_BUF;

    /* Column-major, height 32: card 202 slider. Face left (marquee-left = run left). */
    r = hd_canvas_init(&cv, out + HD_FILE_OVERHEAD, cap - HD_FILE_OVERHEAD,
                       (uint16_t)PM_MQ_COLS, (uint16_t)PM_MQ_H32, 1);
    if (r != HD_OK) return r;

    for (u = 0; u < PM_MQ_UNITS; u++) {
        int base = (int)(u * PM_MQ_UNIT);
        /* flip=1: mouth on the left. Ghost at the right of the unit = behind. */
        blit(&cv, base + 0, SPR_Y, PAC_OPEN, 1);
        dots(&cv, base + 16);
        blit(&cv, base + 20, SPR_Y, PAC_CLOSED, 1);
        dots(&cv, base + 36);
        blit(&cv, base + 40, SPR_Y, PAC_OPEN, 1);
        dots(&cv, base + 56);
        blit(&cv, base + 58, SPR_Y, GHOST, 1);
    }

    memset(&p, 0, sizeof p);
    p.x = 0;
    p.y = 0;
    p.w = PM_MQ_W;
    p.h = PM_MQ_H;
    p.effect = HD_FX_MARQUEE_LEFT;
    p.speed = PM_MQ_SPEED;
    p.hold_s = 3;
    memcpy(p.uuid, "PACMAN-MARQUEE01", 16);
    p.bitmap = out + HD_FILE_OVERHEAD;
    p.bitmap_len = PM_MQ_BM;
    p.bitmap_w = (uint16_t)PM_MQ_COLS;
    p.column_major = 1;
    return hd_build_program(out, cap, &p);
}
