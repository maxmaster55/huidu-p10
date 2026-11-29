#include "pacman_marquee.h"

#include "huidu/hd_text.h"

#include <string.h>

#define SPR 14
#define SPR_Y 1

/* 14x13 sprites. bit13 = left pixel in the stored rows. */
static const uint16_t PAC_OPEN[SPR] = {
    0x0ffc, 0x1ff8, 0x3fe0, 0x3f80, 0x3e00, 0x3c00, 0x3800,
    0x3c00, 0x3e00, 0x3f80, 0x3fe0, 0x1ff8, 0x0ffc, 0x0000
};
/* Capsule ghost with two eyes, wavy hem — not another circle. */
static const uint16_t GHOST[SPR] = {
    0x07e0, 0x0ff0, 0x1ff8, 0x1ff8, 0x399c, 0x399c, 0x1ff8,
    0x1ff8, 0x1ff8, 0x1ff8, 0x1ff8, 0x1b6c, 0x1248, 0x0000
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

/* 3x3 pellet, reads as a point on 16-px P10. */
static void pellet(hd_canvas_t *c, int x, int y)
{
    int dx, dy;
    for (dy = 0; dy < 3; dy++)
        for (dx = 0; dx < 3; dx++)
            hd_canvas_set(c, x + dx, y + dy);
}

int pm_marquee_build(uint8_t *out, size_t cap)
{
    hd_canvas_t cv;
    hd_program_t p;
    unsigned u;
    int r, i;

    if (!out) return HD_ERR_ARG;
    if (cap < HD_FILE_OVERHEAD + PM_MQ_BM) return HD_ERR_BUF;

    /* Marquee-left: scene runs left. Mouth on the left. Ghost behind (to the right). */
    r = hd_canvas_init(&cv, out + HD_FILE_OVERHEAD, cap - HD_FILE_OVERHEAD,
                       (uint16_t)PM_MQ_COLS, (uint16_t)PM_MQ_H32, 1);
    if (r != HD_OK) return r;

    for (u = 0; u < PM_MQ_UNITS; u++) {
        int base = (int)(u * PM_MQ_UNIT);
        /* Pellets in front of Pac-Man (left side). */
        for (i = 0; i < 6; i++)
            pellet(&cv, base + 6 + i * 8, 7);
        /* One Pac-Man, mouth facing the pellets. */
        blit(&cv, base + 54, SPR_Y, PAC_OPEN, 1);
        /* Gap, then one ghost chasing. */
        blit(&cv, base + 88, SPR_Y, GHOST, 1);
        /* columns 102..127 stay empty so the loop does not pack scenes. */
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
