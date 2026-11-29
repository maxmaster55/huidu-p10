/* 96x16 Pac-Man chase loop for 1-bit LED strips (3x P10). Portable C99.
 * Large Pac-Man (~14x13) chomps dots while a same-size ghost chases;
 * a power pellet reverses the chase, then the scene resets. Forever.
 * Framebuffer = Huidu page bitmap: row-major, stride = w/8, MSB left, 1 = lit. */
#ifndef PACMAN_H
#define PACMAN_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PM_W 96
#define PM_H 16
#define PM_MAX_W PM_W
#define PM_MAX_H PM_H
#define PM_SPR 14
#define PM_FB_BYTES (PM_MAX_W / 8 * PM_MAX_H)

typedef enum { PM_NONE = 0, PM_UP, PM_DOWN, PM_LEFT, PM_RIGHT } pm_dir_t;

typedef struct {
    uint16_t w, h, stride;
    int16_t px, gx;          /* sprite left edge, pixels */
    int8_t pdir, gdir;       /* +1 right, -1 left */
    uint8_t mouth;           /* 0 closed, 1 half, 2 open, 3 half */
    uint8_t fright;          /* ghost fleeing */
    uint8_t pellet_on;
    int16_t pellet_x;
    uint16_t fright_t;
    uint32_t tick_count, rng;
    uint8_t dots[PM_W];      /* 1 = small, 2 = power */
    uint8_t fb[PM_FB_BYTES];
} pacman_t;

int pm_init(pacman_t *g, unsigned w, unsigned h, uint32_t seed);
void pm_new_game(pacman_t *g);
void pm_tick(pacman_t *g, pm_dir_t in);
void pm_render(pacman_t *g);
pm_dir_t pm_ai_input(const pacman_t *g);

#ifdef __cplusplus
}
#endif
#endif
