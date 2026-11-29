/* Portable Pac-Man core for 1-bit LED panels. See pacman.h. */
#include "pacman.h"
#include <string.h>

/* ---- mazes: '#' wall, '.' pellet, 'o' power pellet, ' ' empty --------------
 * mirror=1: rows give the left half; the right half is the mirror image. */
typedef struct {
    uint8_t tw, th, mirror, n_ghosts;
    const char *rows[PM_MAX_TH];
    int8_t pac[2];
    int8_t ghost[PM_MAX_GHOSTS][2];
} pm_maze_t;

static const pm_maze_t MAZE_32x16 = {
    16, 8, 0, 2,
    {"o..............o",
     ".##.###..###.##.",
     "................",
     ".##.#......#.##.",
     "....#.####.#....",
     ".##.#......#.##.",
     ".##.###..###.##.",
     "o..............o"},
    {7, 5}, {{6, 3}, {9, 3}, {0, 0}}
};

static const pm_maze_t MAZE_64x16 = {
    32, 8, 1, 3,
    {"o...............",
     ".###.##.###.###.",
     "................",
     ".##.#.##..#.#...",
     "....#..#..#.....",
     ".##.#.##..#.#...",
     ".###.##.###.###.",
     "o..............."},
    {15, 4}, {{12, 2}, {19, 2}, {15, 2}}
};

static const pm_maze_t MAZE_64x32 = {
    32, 16, 1, 3,
    {"o...............",
     ".###.##.####.##.",
     ".###.##.####.##.",
     "................",
     ".##.#.####.#.##.",
     "....#........#..",
     ".##.#.##..#.#.##",
     ".....#..........",
     ".....#..........",
     ".##.#.##..#.#.##",
     "....#........#..",
     ".##.#.####.#.##.",
     "................",
     ".###.##.####.##.",
     ".###.##.####.##.",
     "o..............."},
    {15, 8}, {{12, 3}, {19, 3}, {15, 12}}
};

static const pm_maze_t *maze_of(const pacman_t *g)
{
    return g->maze_id == 0 ? &MAZE_32x16 : g->maze_id == 1 ? &MAZE_64x16 : &MAZE_64x32;
}

/* ---- helpers --------------------------------------------------------------- */
static const int8_t DX[5] = {0, 0, 0, -1, 1};
static const int8_t DY[5] = {0, -1, 1, 0, 0};

static pm_dir_t opposite(unsigned d)
{
    return d == PM_UP ? PM_DOWN : d == PM_DOWN ? PM_UP : d == PM_LEFT ? PM_RIGHT : d == PM_RIGHT ? PM_LEFT : PM_NONE;
}

static uint32_t rnd(pacman_t *g)
{
    g->rng = g->rng * 1664525u + 1013904223u;
    return g->rng >> 16;
}

static int wrapx(const pacman_t *g, int x)
{
    while (x < 0) x += g->tw;
    return x % g->tw;
}

static int passable(const pacman_t *g, int x, int y)
{
    if (y < 0 || y >= g->th) return 0;
    return g->tile[y][wrapx(g, x)] != PM_T_WALL;
}

static int dist2(const pacman_t *g, int ax, int ay, int bx, int by)
{
    int dx = ax - bx, dy = ay - by;
    if (dx < 0) dx = -dx;
    if (dx > g->tw / 2) dx = g->tw - dx;
    return dx * dx + dy * dy;
}

/* ---- setup ----------------------------------------------------------------- */
static void reset_actors(pacman_t *g)
{
    const pm_maze_t *m = maze_of(g);
    unsigned i;
    g->px = g->ppx = m->pac[0];
    g->py = g->ppy = m->pac[1];
    g->pdir = PM_NONE;
    g->want = PM_NONE;
    g->n_ghosts = m->n_ghosts;
    for (i = 0; i < PM_MAX_GHOSTS; i++) {
        pm_ghost_t *q = &g->gh[i];
        q->x = q->px = m->ghost[i][0];
        q->y = q->py = m->ghost[i][1];
        q->dir = PM_NONE;
        q->fr = 0;
        q->wait = (uint8_t)(4 + 14 * i);
    }
    g->fright_t = 0;
    g->combo = 0;
    g->chase = 0;
    g->phase = 0;
    g->phase_t = (uint16_t)(24 - 6 * (g->level - 1));
    g->play_t = 0;
}

static void load_level(pacman_t *g)
{
    const pm_maze_t *m = maze_of(g);
    unsigned x, y, hw = m->mirror ? m->tw / 2u : m->tw;
    g->pellets_left = 0;
    memset(g->tile, PM_T_WALL, sizeof g->tile);
    for (y = 0; y < m->th; y++)
        for (x = 0; x < m->tw; x++) {
            unsigned sx = x < hw ? x : (m->tw - 1 - x);
            char c = m->rows[y][sx];
            uint8_t t = c == '#' ? PM_T_WALL : c == '.' ? PM_T_PELLET : c == 'o' ? PM_T_POWER : PM_T_EMPTY;
            g->tile[y][x] = t;
        }
    g->tile[m->pac[1]][m->pac[0]] = PM_T_EMPTY;
    for (x = 0; x < m->n_ghosts; x++) g->tile[m->ghost[x][1]][m->ghost[x][0]] = PM_T_EMPTY;
    for (y = 0; y < m->th; y++)
        for (x = 0; x < m->tw; x++)
            if (g->tile[y][x] == PM_T_PELLET || g->tile[y][x] == PM_T_POWER) g->pellets_left++;
    reset_actors(g);
}

int pm_init(pacman_t *g, unsigned w, unsigned h, uint32_t seed)
{
    if (w == 32 && h == 16) g->maze_id = 0;
    else if (w == 64 && h == 16) g->maze_id = 1;
    else if (w == 64 && h == 32) g->maze_id = 2;
    else return -1;
    memset(g, 0, sizeof *g);
    if (w == 32 && h == 16) g->maze_id = 0;
    else if (w == 64 && h == 16) g->maze_id = 1;
    else g->maze_id = 2;
    g->w = (uint16_t)w; g->h = (uint16_t)h;
    g->tw = (uint16_t)(w / PM_TILE); g->th = (uint16_t)(h / PM_TILE);
    g->stride = (uint16_t)(w / 8);
    g->rng = seed ? seed : 1u;
    pm_new_game(g);
    return 0;
}

static void enter(pacman_t *g, pm_state_t s, unsigned timer)
{
    g->state = (uint8_t)s;
    g->timer = (uint16_t)timer;
}

void pm_new_game(pacman_t *g)
{
    g->level = 1;
    g->lives = PM_LIVES;
    g->score = 0;
    g->tick_count = 0;
    g->events = 0;
    load_level(g);
    enter(g, PM_ST_READY, 12);
    pm_render(g);
}

/* ---- gameplay -------------------------------------------------------------- */
static int hit(pacman_t *g, unsigned i)
{
    pm_ghost_t *q = &g->gh[i];
    if (q->fr) {
        g->score += 200u << g->combo;
        if (g->combo < 3) g->combo++;
        q->fr = 0;
        q->x = q->px = maze_of(g)->ghost[i][0];
        q->y = q->py = maze_of(g)->ghost[i][1];
        q->dir = PM_NONE;
        q->wait = 10;
        g->events |= PM_EV_GHOST;
        return 0;
    }
    g->lives--;
    g->events |= PM_EV_DIED;
    enter(g, PM_ST_DYING, 10);
    return 1;
}

/* Returns 1 if pacman died. only>=0 checks a single ghost. */
static int collide(pacman_t *g, int only)
{
    unsigned i;
    for (i = 0; i < g->n_ghosts; i++) {
        pm_ghost_t *q = &g->gh[i];
        int same, swap;
        if (only >= 0 && (unsigned)only != i) continue;
        same = q->x == g->px && q->y == g->py;
        swap = q->x == g->ppx && q->y == g->ppy && q->px == g->px && q->py == g->py;
        if ((same || swap) && hit(g, i)) return 1;
    }
    return 0;
}

static void pac_step(pacman_t *g)
{
    unsigned d = g->pdir;
    int nx, ny;
    g->ppx = g->px; g->ppy = g->py;
    if (g->want != PM_NONE && passable(g, g->px + DX[g->want], g->py + DY[g->want])) d = g->want;
    if (d == PM_NONE || !passable(g, g->px + DX[d], g->py + DY[d])) { g->pdir = PM_NONE; return; }
    g->pdir = (uint8_t)d;
    nx = wrapx(g, g->px + DX[d]); ny = g->py + DY[d];
    g->px = (int8_t)nx; g->py = (int8_t)ny;
    if (g->tile[ny][nx] == PM_T_PELLET) {
        g->tile[ny][nx] = PM_T_EMPTY; g->pellets_left--; g->score += 10; g->events |= PM_EV_PELLET;
    } else if (g->tile[ny][nx] == PM_T_POWER) {
        unsigned i;
        g->tile[ny][nx] = PM_T_EMPTY; g->pellets_left--; g->score += 50; g->events |= PM_EV_POWER;
        g->fright_t = (uint16_t)(40 - 8 * (g->level - 1));
        g->combo = 0;
        for (i = 0; i < g->n_ghosts; i++)
            if (g->gh[i].wait == 0 || 1) { g->gh[i].fr = 1; if (g->gh[i].wait == 0) g->gh[i].dir = opposite(g->gh[i].dir); }
    }
}

static void ghost_target(const pacman_t *g, unsigned i, int *tx, int *ty)
{
    static const int8_t corner[3][2] = {{1, 0}, {-2, 0}, {1, 100}};
    int k = (int)i;
    if (!g->chase) {
        *tx = corner[k][0] < 0 ? g->tw + corner[k][0] : corner[k][0];
        *ty = corner[k][1] >= 100 ? g->th - 1 : corner[k][1];
        return;
    }
    *tx = g->px; *ty = g->py;
    if (i == 1) { *tx += 2 * DX[g->pdir]; *ty += 2 * DY[g->pdir]; }
    else if (i == 2 && dist2(g, g->gh[i].x, g->gh[i].y, g->px, g->py) < 25) {
        *tx = 0; *ty = g->th - 1;
    }
}

static void ghost_step(pacman_t *g, unsigned i)
{
    static const uint8_t order[4] = {PM_UP, PM_LEFT, PM_DOWN, PM_RIGHT};
    pm_ghost_t *q = &g->gh[i];
    uint8_t cand[4];
    unsigned n = 0, k, pick = PM_NONE;
    int tx = 0, ty = 0, best = 0x7fffffff;
    for (k = 0; k < 4; k++) {
        unsigned d = order[k];
        if (d == opposite(q->dir)) continue;
        if (passable(g, q->x + DX[d], q->y + DY[d])) cand[n++] = (uint8_t)d;
    }
    if (!n && passable(g, q->x + DX[opposite(q->dir)], q->y + DY[opposite(q->dir)])) cand[n++] = (uint8_t)opposite(q->dir);
    if (!n) return;
    if (q->fr) {
        pick = cand[rnd(g) % n];
    } else {
        ghost_target(g, i, &tx, &ty);
        for (k = 0; k < n; k++) {
            int d2 = dist2(g, q->x + DX[cand[k]], q->y + DY[cand[k]], tx, ty);
            if (d2 < best) { best = d2; pick = cand[k]; }
        }
    }
    q->px = q->x; q->py = q->y;
    q->dir = (uint8_t)pick;
    q->x = (int8_t)wrapx(g, q->x + DX[pick]);
    q->y = (int8_t)(q->y + DY[pick]);
}

static void step_play(pacman_t *g)
{
    unsigned i;
    g->play_t++;
    if (g->phase < 5 && --g->phase_t == 0) {
        static const uint8_t len[5] = {0, 70, 24, 70, 16};
        g->phase++;
        g->chase = (uint8_t)(g->phase & 1);
        g->phase_t = g->phase >= 5 ? 0 : (uint16_t)(len[g->phase] > 30 ? len[g->phase] : len[g->phase] - 2 * (g->level - 1));
        for (i = 0; i < g->n_ghosts; i++)
            if (!g->gh[i].wait) g->gh[i].dir = opposite(g->gh[i].dir);
        if (g->phase >= 5) g->phase_t = 0xffff;
    }
    pac_step(g);
    if (collide(g, -1)) return;
    if (g->pellets_left == 0) {
        g->events |= PM_EV_LEVEL;
        if (g->level >= PM_LEVELS) { g->events |= PM_EV_WIN; enter(g, PM_ST_WIN, 0); }
        else enter(g, PM_ST_LEVEL, 24);
        return;
    }
    for (i = 0; i < g->n_ghosts; i++) {
        pm_ghost_t *q = &g->gh[i];
        unsigned spd = q->fr ? 4u : (unsigned)(5 + g->level);
        q->px = q->x; q->py = q->y;
        if (q->wait) { q->wait--; continue; }
        if ((g->play_t & 7u) >= spd) continue;
        ghost_step(g, i);
        if (collide(g, (int)i)) return;
    }
    if (g->fright_t) {
        if (--g->fright_t == 0) {
            for (i = 0; i < g->n_ghosts; i++) g->gh[i].fr = 0;
            g->combo = 0;
        }
    }
}

void pm_tick(pacman_t *g, pm_dir_t in)
{
    g->events = 0;
    g->tick_count++;
    if (in != PM_NONE) g->want = (uint8_t)in;
    switch (g->state) {
    case PM_ST_READY:
        if (g->timer && --g->timer == 0) g->state = PM_ST_PLAY;
        break;
    case PM_ST_PLAY:
        step_play(g);
        break;
    case PM_ST_DYING:
        if (--g->timer == 0) {
            if (g->lives == 0) { g->events |= PM_EV_LOSE; enter(g, PM_ST_LOSE, 0); }
            else { reset_actors(g); enter(g, PM_ST_READY, 12); }
        }
        break;
    case PM_ST_LEVEL:
        if (--g->timer == 0) { g->level++; load_level(g); enter(g, PM_ST_READY, 12); }
        break;
    default: /* WIN / LOSE: any direction after a short pause restarts */
        g->timer++;
        if (in != PM_NONE && g->timer > 12) { pm_new_game(g); return; }
        break;
    }
    pm_render(g);
}

/* ---- rendering ------------------------------------------------------------- */
static void put(pacman_t *g, int x, int y)
{
    if (x < 0 || y < 0 || x >= g->w || y >= g->h) return;
    g->fb[y * g->stride + x / 8] |= (uint8_t)(0x80u >> (x & 7));
}

static void tile_px(pacman_t *g, int tx, int ty, unsigned mask) /* mask bits: 1=(0,0) 2=(1,0) 4=(0,1) 8=(1,1) */
{
    if (mask & 1) put(g, tx * 2, ty * 2);
    if (mask & 2) put(g, tx * 2 + 1, ty * 2);
    if (mask & 4) put(g, tx * 2, ty * 2 + 1);
    if (mask & 8) put(g, tx * 2 + 1, ty * 2 + 1);
}

/* 3x5 glyphs, 5 octal rows */
#define GL(a, b, c, d, e) ((uint16_t)(((a) << 12) | ((b) << 9) | ((c) << 6) | ((d) << 3) | (e)))
static uint16_t glyph(char c)
{
    switch (c) {
    case '0': case 'O': return GL(7, 5, 5, 5, 7);
    case '1': return GL(2, 6, 2, 2, 7);
    case '2': return GL(7, 1, 7, 4, 7);
    case '3': return GL(7, 1, 7, 1, 7);
    case '4': return GL(5, 5, 7, 1, 1);
    case '5': case 'S': return GL(7, 4, 7, 1, 7);
    case '6': return GL(7, 4, 7, 5, 7);
    case '7': return GL(7, 1, 1, 1, 1);
    case '8': return GL(7, 5, 7, 5, 7);
    case '9': return GL(7, 5, 7, 1, 7);
    case 'E': return GL(7, 4, 7, 4, 7);
    case 'I': return GL(7, 2, 2, 2, 7);
    case 'L': return GL(4, 4, 4, 4, 7);
    case 'N': return GL(7, 5, 5, 5, 5);
    case 'U': return GL(5, 5, 5, 5, 7);
    case 'W': return GL(5, 5, 7, 7, 5);
    case 'Y': return GL(5, 5, 2, 2, 2);
    default: return 0;
    }
}

static unsigned text_w(const char *s) { unsigned n = (unsigned)strlen(s); return n ? n * 4 - 1 : 0; }

static void text(pacman_t *g, int x, int y, const char *s)
{
    for (; *s; s++, x += 4) {
        uint16_t gl = glyph(*s);
        int r, c;
        for (r = 0; r < 5; r++)
            for (c = 0; c < 3; c++)
                if (gl & (1u << ((4 - r) * 3 + (2 - c)))) put(g, x + c, y + r);
    }
}

static void number(char *buf, uint32_t v)
{
    char t[12]; unsigned n = 0, i;
    if (v > 99999) v = 99999;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    for (i = 0; i < n; i++) buf[i] = t[n - 1 - i];
    buf[n] = 0;
}

static void banner(pacman_t *g, const char *top)
{
    char num[12];
    int y0 = ((int)g->h - 13) / 2;
    number(num, g->score);
    text(g, ((int)g->w - (int)text_w(top)) / 2, y0, top);
    text(g, ((int)g->w - (int)text_w(num)) / 2, y0 + 8, num);
}

void pm_render(pacman_t *g)
{
    unsigned x, y, i, a = g->tick_count;
    memset(g->fb, 0, (size_t)g->stride * g->h);
    if (g->state == PM_ST_WIN) { banner(g, "YOU WIN"); return; }
    if (g->state == PM_ST_LOSE) { banner(g, "YOU LOSE"); return; }
    if (g->state == PM_ST_LEVEL) {
        char t[3] = {'L', (char)('0' + g->level + 1), 0};
        char num[12];
        int yy = ((int)g->h - 13) / 2;
        number(num, g->score);
        text(g, 1, yy, t);
        for (i = 0; i < g->lives; i++) { /* one 2x2 block per remaining life */
            put(g, (int)g->w - 3 - (int)i * 3, yy + 1); put(g, (int)g->w - 2 - (int)i * 3, yy + 1);
            put(g, (int)g->w - 3 - (int)i * 3, yy + 2); put(g, (int)g->w - 2 - (int)i * 3, yy + 2);
        }
        text(g, ((int)g->w - (int)text_w(num)) / 2, yy + 8, num);
        return;
    }
    for (y = 0; y < g->th; y++)
        for (x = 0; x < g->tw; x++) {
            uint8_t t = g->tile[y][x];
            if (t == PM_T_WALL) tile_px(g, (int)x, (int)y, 15);
            else if (t == PM_T_PELLET) tile_px(g, (int)x, (int)y, 1);
            else if (t == PM_T_POWER && ((a >> 1) & 1)) tile_px(g, (int)x, (int)y, 15);
        }
    /* ghosts */
    for (i = 0; i < g->n_ghosts; i++) {
        const pm_ghost_t *q = &g->gh[i];
        unsigned m = (a & 1) ? 9u : 6u;       /* diagonal checker, flips each tick */
        if (q->fr) m = (g->fright_t < 10 && (a & 1)) ? 6u : 13u - (a & 1) * 4u;
        tile_px(g, q->x, q->y, m);
    }
    /* pacman */
    if (g->state == PM_ST_DYING) {
        static const uint8_t shrink[4] = {15, 7, 3, 1};
        unsigned k = (10u - g->timer) / 3u;
        tile_px(g, g->px, g->py, k < 4 ? shrink[k] : 0);
    } else if (!(g->state == PM_ST_READY && (a & 2))) {
        unsigned m = 15;
        if (a & 1) { /* mouth open */
            switch (g->pdir) {
            case PM_LEFT: m = 14; break;
            case PM_UP: m = 13; break;
            case PM_DOWN: m = 7; break;
            default: m = 11; break;
            }
        }
        tile_px(g, g->px, g->py, m);
    }
}

/* ---- auto-play ------------------------------------------------------------- */
pm_dir_t pm_ai_input(const pacman_t *g)
{
    static const uint8_t order[4] = {PM_UP, PM_DOWN, PM_LEFT, PM_RIGHT};
    uint8_t blocked[PM_MAX_TH][PM_MAX_TW];
    int16_t queue[PM_MAX_TW * PM_MAX_TH];
    uint8_t first[PM_MAX_TH][PM_MAX_TW];
    uint8_t seen[PM_MAX_TH][PM_MAX_TW];
    unsigned i, k, head = 0, tail = 0, x, y;
    if (g->state >= PM_ST_WIN) return PM_UP;
    static const int radius[3] = {4, 2, 0};
    unsigned pass;
    for (pass = 0; pass < 3; pass++) {
    head = tail = 0;
    memset(blocked, 0, sizeof blocked);
    memset(seen, 0, sizeof seen);
    for (i = 0; i < g->n_ghosts; i++) {
        const pm_ghost_t *q = &g->gh[i];
        int safe = q->fr && g->fright_t > 6;
        if (safe) continue;
        for (y = 0; y < g->th; y++)
            for (x = 0; x < g->tw; x++) {
                int d = dist2(g, (int)x, (int)y, q->x, q->y);
                if (d <= radius[pass]) blocked[y][x] = 1;
            }
    }
    blocked[g->py][g->px] = 0;
    seen[g->py][g->px] = 1;
    queue[tail++] = (int16_t)(g->py * g->tw + g->px);
    while (head < tail) {
        int cur = queue[head++], cx = cur % g->tw, cy = cur / g->tw;
        if (!(cx == g->px && cy == g->py)) {
            int goal = g->tile[cy][cx] >= PM_T_PELLET;
            for (i = 0; i < g->n_ghosts; i++)
                if (g->gh[i].fr && g->fright_t > 6 && g->gh[i].x == cx && g->gh[i].y == cy) goal = 1;
            if (goal) return (pm_dir_t)first[cy][cx];
        }
        for (k = 0; k < 4; k++) {
            int nx = cx + DX[order[k]], ny = cy + DY[order[k]];
            if (!passable(g, nx, ny)) continue;
            nx = wrapx(g, nx);
            if (seen[ny][nx] || blocked[ny][nx]) continue;
            seen[ny][nx] = 1;
            first[ny][nx] = (cx == g->px && cy == g->py) ? order[k] : first[cy][cx];
            queue[tail++] = (int16_t)(ny * g->tw + nx);
        }
    }
    }
    { /* nothing safe: run from the nearest ghost */
        int bestd = -1; pm_dir_t bd = PM_NONE;
        for (k = 0; k < 4; k++) {
            int nx = g->px + DX[order[k]], ny = g->py + DY[order[k]], md = 1 << 20;
            if (!passable(g, nx, ny)) continue;
            for (i = 0; i < g->n_ghosts; i++) {
                int d = dist2(g, nx, ny, g->gh[i].x, g->gh[i].y);
                if (d < md) md = d;
            }
            if (md > bestd) { bestd = md; bd = (pm_dir_t)order[k]; }
        }
        return bd;
    }
}
