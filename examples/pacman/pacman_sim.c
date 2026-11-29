/* Terminal Pac-Man simulator + headless demo recorder.
 *   pacman_sim [--size WxH] [--seed N] [--fps N] [--ai]     play (arrows/WASD, q quits)
 *   pacman_sim --demo FRAMES [--size WxH] [--seed N] --raw out.bin   headless auto-play,
 *       writes FRAMES raw framebuffers (stride=w/8, MSB-left) for tools/make_gif.py */
#define _POSIX_C_SOURCE 200809L
#include <stdlib.h>
#include "pm_term.h"

static void draw(const pacman_t *g)
{
    static char out[PM_MAX_W * PM_MAX_H * 12 + 256];
    char *p = out;
    unsigned x, y;
    p += sprintf(p, "\x1b[H\x1b[2Jscore %u  lives %u  level %u  state %u   (arrows/WASD, q quits)\r\n",
                 (unsigned)g->score, g->lives, g->level, g->state);
    for (y = 0; y < g->h; y++) {
        for (x = 0; x < g->w; x++) {
            int on = g->fb[y * g->stride + x / 8] & (0x80 >> (x & 7));
            p += sprintf(p, on ? "\x1b[93m\xe2\x96\x88\xe2\x96\x88\x1b[0m" : "\x1b[90m\xc2\xb7 \x1b[0m");
        }
        p += sprintf(p, "\r\n");
    }
    fwrite(out, 1, (size_t)(p - out), stdout);
    fflush(stdout);
}

int main(int argc, char **argv)
{
    static pacman_t g;
    unsigned w = 32, h = 16, fps = 8, demo = 0, seed = 1;
    int ai = 0, quit = 0, i;
    const char *raw = NULL;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--size") && i + 1 < argc) sscanf(argv[++i], "%ux%u", &w, &h);
        else if (!strcmp(argv[i], "--seed") && i + 1 < argc) seed = (unsigned)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--fps") && i + 1 < argc) fps = (unsigned)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--ai")) ai = 1;
        else if (!strcmp(argv[i], "--demo") && i + 1 < argc) demo = (unsigned)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--raw") && i + 1 < argc) raw = argv[++i];
        else { fprintf(stderr, "usage: see source header\n"); return 2; }
    }
    if (pm_init(&g, w, h, seed)) { fprintf(stderr, "unsupported size %ux%u (32x16, 64x16, 64x32)\n", w, h); return 2; }
    if (demo) {
        FILE *f = raw ? fopen(raw, "wb") : NULL;
        unsigned n;
        if (!f) { fprintf(stderr, "--raw out.bin required\n"); return 2; }
        for (n = 0; n < demo; n++) {
            pm_tick(&g, pm_ai_input(&g));
            fwrite(g.fb, 1, (size_t)g.stride * g.h, f);
        }
        fclose(f);
        fprintf(stderr, "demo: %u frames %ux%u, score %u, level %u, lives %u, state %u\n",
                demo, w, h, (unsigned)g.score, g.level, g.lives, g.state);
        return 0;
    }
    if (pm_term_raw()) { fprintf(stderr, "stdin is not a terminal (use --demo for headless)\n"); return 1; }
    atexit(pm_term_restore);
    printf("\x1b[?25l");
    while (!quit) {
        pm_dir_t k = pm_term_poll(1000 / (fps ? fps : 8), &quit);
        pm_tick(&g, ai ? pm_ai_input(&g) : k);
        draw(&g);
    }
    printf("\x1b[?25h\r\nfinal score %u\r\n", (unsigned)g.score);
    return 0;
}
