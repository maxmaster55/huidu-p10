#include "pacman.h"

#include <string.h>

#define SPR_Y 1
#define DOT_Y 7
#define PAC_SPD 4
#define GHOST_SPD 3
#define FLEE_SPD 5
#define FLEE_TICKS 10

/* bit13 = left pixel; 14x13 lit (last row empty). */
static const uint16_t PAC_CLOSED[PM_SPR] = {
    0x0ffc, 0x1ffe, 0x3fff, 0x3fff, 0x3fff, 0x3fff, 0x3fff,
    0x3fff, 0x3fff, 0x3fff, 0x3fff, 0x1ffe, 0x0ffc, 0x0000
};
static const uint16_t PAC_HALF[PM_SPR] = {
    0x0ffc, 0x1ffe, 0x3ffc, 0x3ff8, 0x3fe0, 0x3fc0, 0x3f80,
    0x3fc0, 0x3fe0, 0x3ff8, 0x3ffc, 0x1ffe, 0x0ffc, 0x0000
};
static const uint16_t PAC_OPEN[PM_SPR] = {
    0x0ffc, 0x1ff8, 0x3fe0, 0x3f80, 0x3e00, 0x3c00, 0x3800,
    0x3c00, 0x3e00, 0x3f80, 0x3fe0, 0x1ff8, 0x0ffc, 0x0000
};
static const uint16_t GHOST[PM_SPR] = {
    0x0ffc, 0x1ffe, 0x3fff, 0x339f, 0x339f, 0x3fff, 0x3fff,
    0x3fff, 0x3fff, 0x3fff, 0x3bbb, 0x3333, 0x2222, 0x0000
};
static const uint16_t GHOST_FR[PM_SPR] = {
    0x0ffc, 0x1ffe, 0x3fff, 0x39cf, 0x39cf, 0x3fff, 0x3007,
    0x3fff, 0x3fff, 0x3fff, 0x3bbb, 0x3333, 0x2222, 0x0000
};

static void put(pacman_t *g, int x, int y)
{
    if ((unsigned)x >= g->w || (unsigned)y >= g->h) return;
    g->fb[(unsigned)y * g->stride + (unsigned)x / 8] |= (uint8_t)(0x80u >> ((unsigned)x & 7));
}

static void blit(pacman_t *g, int ox, int oy, const uint16_t *rows, int flip)
{
    int r, c;
    for (r = 0; r < PM_SPR; r++) {
        uint16_t bits = rows[r];
        for (c = 0; c < PM_SPR; c++) {
            unsigned on = flip ? (bits & (1u << c)) : (bits & (1u << (PM_SPR - 1 - c)));
            if (on) put(g, ox + c, oy + r);
        }
    }
}

static int overlap(int ax, int bx)
{
    return ax < bx + PM_SPR && bx < ax + PM_SPR;
}

static void fill_dots(pacman_t *g)
{
    int x;
    memset(g->dots, 0, sizeof g->dots);
    for (x = 18; x < PM_W - 8; x += 6) g->dots[x] = 1;
    g->pellet_x = 72;
    g->pellet_on = 1;
    g->dots[72] = 2;
}

static void reset_scene(pacman_t *g)
{
    g->px = 2;
    g->gx = -18;
    g->pdir = 1;
    g->gdir = 1;
    g->mouth = 0;
    g->fright = 0;
    g->fright_t = 0;
    fill_dots(g);
}

void pm_new_game(pacman_t *g)
{
    g->tick_count = 0;
    reset_scene(g);
    pm_render(g);
}

int pm_init(pacman_t *g, unsigned w, unsigned h, uint32_t seed)
{
    if (w != PM_W || h != PM_H) return -1;
    memset(g, 0, sizeof *g);
    g->w = PM_W;
    g->h = PM_H;
    g->stride = (uint16_t)(PM_W / 8);
    g->rng = seed ? seed : 1u;
    pm_new_game(g);
    return 0;
}

static void eat(pacman_t *g)
{
    int mouth = g->pdir > 0 ? g->px + PM_SPR - 2 : g->px + 1;
    int x, hit_power = 0;
    for (x = mouth - 2; x <= mouth + 2; x++) {
        if (x < 0 || x >= PM_W) continue;
        if (g->dots[x] == 2) hit_power = 1;
        g->dots[x] = 0;
    }
    if (g->pellet_on && mouth + 2 >= g->pellet_x && mouth - 2 <= g->pellet_x + 4) {
        hit_power = 1;
        g->pellet_on = 0;
        if (g->pellet_x >= 0 && g->pellet_x < PM_W) g->dots[g->pellet_x] = 0;
    }
    if (hit_power && !g->fright) {
        g->pdir = (int8_t)-g->pdir;
        g->gdir = g->pdir;
        g->fright = 1;
        g->fright_t = FLEE_TICKS;
    }
}

void pm_tick(pacman_t *g, pm_dir_t in)
{
    int gspd;
    (void)in;
    g->tick_count++;
    g->mouth = (uint8_t)((g->mouth + 1) & 3);
    g->px = (int16_t)(g->px + PAC_SPD * g->pdir);
    gspd = g->fright ? FLEE_SPD : GHOST_SPD;
    g->gx = (int16_t)(g->gx + gspd * g->gdir);
    eat(g);
    if (g->fright) {
        if (g->fright_t) g->fright_t--;
        if (g->fright_t == 0) reset_scene(g);
    } else if (overlap(g->px, g->gx) || g->px > PM_W - 4 || g->px < -PM_SPR + 2) {
        reset_scene(g);
    }
    pm_render(g);
}

void pm_render(pacman_t *g)
{
    int x, dy, dx;
    const uint16_t *pac, *gh;
    memset(g->fb, 0, (size_t)g->stride * g->h);
    for (x = 0; x < PM_W; x++) {
        if (g->dots[x] == 1) {
            put(g, x, DOT_Y);
            put(g, x + 1, DOT_Y);
            put(g, x, DOT_Y + 1);
            put(g, x + 1, DOT_Y + 1);
        }
    }
    if (g->pellet_on) {
        for (dy = 0; dy < 5; dy++)
            for (dx = 0; dx < 5; dx++) {
                if ((dx == 0 || dx == 4) && (dy == 0 || dy == 4)) continue;
                put(g, g->pellet_x + dx, 5 + dy);
            }
    }
    pac = g->mouth == 0 ? PAC_CLOSED : g->mouth == 2 ? PAC_OPEN : PAC_HALF;
    gh = g->fright && (g->tick_count & 1) ? GHOST_FR : GHOST;
    blit(g, g->gx, SPR_Y, gh, g->gdir < 0);
    blit(g, g->px, SPR_Y, pac, g->pdir < 0);
}

pm_dir_t pm_ai_input(const pacman_t *g)
{
    (void)g;
    return PM_NONE;
}
