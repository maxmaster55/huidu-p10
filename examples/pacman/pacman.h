/* Tiny Pac-Man for 1-bit LED panels (P10 32x16 and chains). Portable C99:
 * no malloc, no OS calls, deterministic. Tile = 2x2 pixels.
 * Supported sizes: 32x16, 64x16, 64x32 (pm_init returns <0 otherwise).
 *
 * Framebuffer layout == Huidu page bitmap: row-major, stride = w/8 bytes,
 * MSB = leftmost pixel, 1 = lit. */
#ifndef PACMAN_H
#define PACMAN_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PM_MAX_W 64
#define PM_MAX_H 32
#define PM_TILE 2
#define PM_MAX_TW (PM_MAX_W / PM_TILE)
#define PM_MAX_TH (PM_MAX_H / PM_TILE)
#define PM_MAX_GHOSTS 3
#define PM_LEVELS 3
#define PM_LIVES 3
#define PM_FB_BYTES (PM_MAX_W / 8 * PM_MAX_H)

typedef enum { PM_NONE = 0, PM_UP, PM_DOWN, PM_LEFT, PM_RIGHT } pm_dir_t;
typedef enum { PM_ST_READY, PM_ST_PLAY, PM_ST_DYING, PM_ST_LEVEL, PM_ST_WIN, PM_ST_LOSE } pm_state_t;
enum { PM_T_EMPTY = 0, PM_T_WALL, PM_T_PELLET, PM_T_POWER };
enum { PM_EV_PELLET = 1, PM_EV_POWER = 2, PM_EV_GHOST = 4, PM_EV_DIED = 8,
       PM_EV_LEVEL = 16, PM_EV_WIN = 32, PM_EV_LOSE = 64 };

typedef struct {
    int8_t x, y, px, py;  /* tile, previous tile */
    uint8_t dir;          /* pm_dir_t */
    uint8_t fr;           /* frightened */
    uint8_t wait;         /* release countdown (play ticks) */
} pm_ghost_t;

typedef struct {
    uint16_t w, h, tw, th, stride;
    uint8_t state, level, lives, want, n_ghosts;
    uint8_t pdir, combo;
    int8_t px, py, ppx, ppy;      /* pacman tile / previous tile */
    uint8_t chase;                /* ghost global mode: 0 scatter, 1 chase */
    uint8_t phase;                /* index into mode schedule */
    uint16_t phase_t, fright_t, timer;
    uint16_t pellets_left;
    uint32_t score, tick_count, play_t, rng;
    uint32_t events;              /* PM_EV_* of the last tick */
    uint8_t maze_id;
    pm_ghost_t gh[PM_MAX_GHOSTS];
    uint8_t tile[PM_MAX_TH][PM_MAX_TW];
    uint8_t fb[PM_FB_BYTES];
} pacman_t;

/* Returns 0, or <0 for an unsupported size. */
int pm_init(pacman_t *g, unsigned w, unsigned h, uint32_t seed);
/* Restart the game (same size, rng continues). */
void pm_new_game(pacman_t *g);
/* Advance one tick. in = requested direction (PM_NONE keeps the last request).
 * The framebuffer (g->fb) is redrawn at the end of every tick. */
void pm_tick(pacman_t *g, pm_dir_t in);
void pm_render(pacman_t *g);
/* Simple auto-play: BFS to nearest pellet avoiding ghosts. Pure function of g. */
pm_dir_t pm_ai_input(const pacman_t *g);
/* Same, but when the game is over, request a restart (so it plays forever). */
static inline int pm_over(const pacman_t *g) { return g->state >= PM_ST_WIN; }

#ifdef __cplusplus
}
#endif
#endif
