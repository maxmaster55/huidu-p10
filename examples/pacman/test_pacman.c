/* Game-logic tests for examples/pacman. */
#include <stdio.h>
#include <string.h>
#include "pacman.h"

static int fails;
#ifndef GOLDEN_SCRIPT_SCORE
#define GOLDEN_SCRIPT_SCORE 130
#define GOLDEN_AI_SCORE 3670
#endif
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static void skip_ready(pacman_t *g) { while (g->state == PM_ST_READY) pm_tick(g, PM_NONE); }

static void test_pellet(void)
{
    static pacman_t g;
    CHECK(pm_init(&g, 32, 16, 1) == 0);
    skip_ready(&g);
    CHECK(g.state == PM_ST_PLAY);
    /* clean row around pacman: pellet to its right, ghosts far/waiting */
    g.tile[g.py][g.px + 1] = PM_T_PELLET;
    { unsigned left = g.pellets_left, sc = g.score;
      pm_tick(&g, PM_RIGHT);
      CHECK(g.px == 8 && g.score == sc + 10 && g.pellets_left == left - 1 && (g.events & PM_EV_PELLET)); }
}

static void test_ghost_kills(void)
{
    static pacman_t g;
    CHECK(pm_init(&g, 32, 16, 1) == 0);
    skip_ready(&g);
    g.gh[0].x = g.px; g.gh[0].y = g.py; g.gh[0].wait = 50;
    { unsigned lives = g.lives;
      pm_tick(&g, PM_NONE);
      CHECK(g.lives == lives - 1 && g.state == PM_ST_DYING && (g.events & PM_EV_DIED)); }
    { int i; for (i = 0; i < 12; i++) pm_tick(&g, PM_NONE); }
    CHECK(g.state == PM_ST_READY || g.state == PM_ST_PLAY);
    CHECK(g.px == 7 && g.py == 5);
    /* frightened ghost is eaten instead */
    pm_init(&g, 32, 16, 1); skip_ready(&g);
    g.gh[0].x = g.px; g.gh[0].y = g.py; g.gh[0].wait = 50; g.gh[0].fr = 1; g.fright_t = 30;
    { unsigned lives = g.lives; pm_tick(&g, PM_NONE);
      CHECK(g.lives == lives && g.score == 200 && (g.events & PM_EV_GHOST)); }
}

static void test_lose_and_win(void)
{
    static pacman_t g;
    int i;
    pm_init(&g, 32, 16, 1);
    for (i = 0; i < 3; i++) {
        skip_ready(&g);
        g.gh[0].x = g.px; g.gh[0].y = g.py; g.gh[0].wait = 50;
        pm_tick(&g, PM_NONE);
        while (g.state == PM_ST_DYING) pm_tick(&g, PM_NONE);
    }
    CHECK(g.state == PM_ST_LOSE && g.lives == 0);
    for (i = 0; i < 20; i++) pm_tick(&g, PM_NONE);
    CHECK(g.state == PM_ST_LOSE);
    pm_tick(&g, PM_UP);
    CHECK(g.state == PM_ST_READY && g.lives == PM_LIVES && g.score == 0);
    /* clear the maze: level screen, then final level => win */
    { unsigned x, y, lv;
      for (lv = 1; lv <= PM_LEVELS; lv++) {
          skip_ready(&g);
          for (y = 0; y < g.th; y++) for (x = 0; x < g.tw; x++)
              if (g.tile[y][x] >= PM_T_PELLET && !(x == (unsigned)g.px + 1 && y == (unsigned)g.py)) g.tile[y][x] = PM_T_EMPTY;
          g.tile[g.py][g.px + 1] = PM_T_PELLET; g.pellets_left = 1;
          g.gh[0].wait = g.gh[1].wait = 100;
          pm_tick(&g, PM_RIGHT);
          if (lv < PM_LEVELS) { CHECK(g.state == PM_ST_LEVEL); while (g.state == PM_ST_LEVEL) pm_tick(&g, PM_NONE); CHECK(g.level == lv + 1); }
      }
      CHECK(g.state == PM_ST_WIN && (g.events & PM_EV_WIN)); }
}

static int reach(const pacman_t *g, int sx, int sy, unsigned *count)
{
    static uint8_t seen[PM_MAX_TH][PM_MAX_TW];
    int q[PM_MAX_TW * PM_MAX_TH], h = 0, t = 0, n = 0;
    memset(seen, 0, sizeof seen);
    seen[sy][sx] = 1; q[t++] = sy * g->tw + sx;
    while (h < t) {
        int c = q[h++], x = c % g->tw, y = c / g->tw, k;
        n++;
        for (k = 0; k < 4; k++) {
            int nx = x + (k == 0 ? -1 : k == 1 ? 1 : 0), ny = y + (k == 2 ? -1 : k == 3 ? 1 : 0);
            if (nx < 0) nx += g->tw; if (nx >= g->tw) nx -= g->tw;
            if (ny < 0 || ny >= g->th || g->tile[ny][nx] == PM_T_WALL || seen[ny][nx]) continue;
            seen[ny][nx] = 1; q[t++] = ny * g->tw + nx;
        }
    }
    *count = (unsigned)n;
    return n;
}

static void test_mazes(void)
{
    static const unsigned sz[3][2] = {{32, 16}, {64, 16}, {64, 32}};
    int i;
    static pacman_t g;
    for (i = 0; i < 3; i++) {
        unsigned x, y, open = 0, got = 0, k;
        CHECK(pm_init(&g, sz[i][0], sz[i][1], 7) == 0);
        for (y = 0; y < g.th; y++) for (x = 0; x < g.tw; x++) if (g.tile[y][x] != PM_T_WALL) open++;
        reach(&g, g.px, g.py, &got);
        CHECK(got == open);                      /* every floor tile reachable */
        for (k = 0; k < g.n_ghosts; k++) CHECK(g.tile[g.gh[k].y][g.gh[k].x] != PM_T_WALL);
        CHECK(g.pellets_left > 20);
        CHECK(g.stride == sz[i][0] / 8);
        printf("maze %ux%u: %u floor tiles, %u pellets\n", sz[i][0], sz[i][1], open, g.pellets_left);
    }
    CHECK(pm_init(&g, 40, 16, 1) < 0);
}

static void test_replay(void)
{
    static pacman_t a, b;
    static const pm_dir_t script[] = {PM_RIGHT, PM_NONE, PM_NONE, PM_UP, PM_NONE, PM_LEFT, PM_NONE, PM_NONE,
                                      PM_DOWN, PM_NONE, PM_RIGHT, PM_NONE, PM_UP, PM_LEFT, PM_NONE, PM_DOWN};
    unsigned i;
    pm_init(&a, 32, 16, 42); pm_init(&b, 32, 16, 42);
    for (i = 0; i < 120; i++) {
        pm_dir_t in = script[i % (sizeof script / sizeof *script)];
        pm_tick(&a, in); pm_tick(&b, in);
    }
    CHECK(a.score == b.score && !memcmp(a.fb, b.fb, sizeof a.fb));
    printf("scripted replay: score %u level %u lives %u state %u\n", (unsigned)a.score, a.level, a.lives, a.state);
    CHECK(a.score == GOLDEN_SCRIPT_SCORE);
    /* autoplay is deterministic too and scores */
    pm_init(&a, 32, 16, 5); pm_init(&b, 32, 16, 5);
    for (i = 0; i < 1500; i++) { pm_tick(&a, pm_ai_input(&a)); pm_tick(&b, pm_ai_input(&b)); }
    CHECK(a.score == b.score && a.score > 100);
    printf("autoplay 1500 ticks: score %u level %u\n", (unsigned)a.score, a.level);
    CHECK(a.score == GOLDEN_AI_SCORE);
}

int main(void)
{
    test_pellet(); test_ghost_kills(); test_lose_and_win(); test_mazes(); test_replay();
    puts(fails ? "pacman tests FAILED" : "pacman tests ok");
    return fails != 0;
}
