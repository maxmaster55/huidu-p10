#include "pacman.h"
#include <stdio.h>
#include <string.h>

static int fails;

#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static unsigned lit(const pacman_t *g)
{
    unsigned n = 0, i, b;
    for (i = 0; i < (unsigned)g->stride * g->h; i++)
        for (b = g->fb[i]; b; b &= (uint8_t)(b - 1)) n++;
    return n;
}

static void test_size(void)
{
    static pacman_t g;
    CHECK(pm_init(&g, 32, 16, 1) != 0);
    CHECK(pm_init(&g, 512, 32, 1) != 0);
    CHECK(pm_init(&g, 96, 16, 1) == 0);
    CHECK(g.w == 96 && g.h == 16 && g.stride == 12);
    CHECK(lit(&g) > 40);
}

static void test_chase_and_loop(void)
{
    static pacman_t g;
    int16_t px0;
    unsigned i, saw_fright = 0, saw_reset = 0, max_lit = 0;
    CHECK(pm_init(&g, 96, 16, 1) == 0);
    px0 = g.px;
    pm_tick(&g, PM_NONE);
    CHECK(g.px > px0);
    CHECK(g.pdir == 1);
    for (i = 0; i < 80; i++) {
        uint8_t fr = g.fright;
        pm_tick(&g, pm_ai_input(&g));
        if (g.fright) saw_fright = 1;
        if (fr && !g.fright && g.px == 2) saw_reset = 1;
        { unsigned n = lit(&g); if (n > max_lit) max_lit = n; }
        CHECK(g.w == 96 && g.h == 16);
    }
    CHECK(saw_fright);
    CHECK(saw_reset);
    CHECK(max_lit > 80);
}

int main(void)
{
    test_size();
    test_chase_and_loop();
    if (fails) { printf("%d failed\n", fails); return 1; }
    printf("ok\n");
    return 0;
}
