/* Stream the auto-playing (or keyboard-driven) Pac-Man to a Huidu card over UDP 6101.
 *   pacman_card --ip <card> [--port 6101] [--size 32x16] [--keys] [--frames N] [--seed N] [--min-ms N]
 * The card takes pixel program files, not a live framebuffer: every game frame is a
 * complete program file (HC/HP/HA/page, 233 B for 32x16) sent with FILE_START/DATA/END and
 * three acknowledgements. Throughput is therefore round-trip bound; stats are printed. */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "huidu/hd_client.h"
#include "hd_port_posix.h"
#include "pm_term.h"

typedef struct { hd_transport_t inner; unsigned long tx_b, rx_b, tx_n, rx_n; } counted_t;
static int c_send(void *ctx, const uint8_t *b, size_t n)
{ counted_t *c = ctx; int r = c->inner.send(c->inner.ctx, b, n); if (r > 0) { c->tx_b += (unsigned long)r; c->tx_n++; } return r; }
static int c_recv(void *ctx, uint8_t *b, size_t cap, uint32_t ms, uint8_t ip[4])
{ counted_t *c = ctx; int r = c->inner.recv(c->inner.ctx, b, cap, ms, ip); if (r > 0) { c->rx_b += (unsigned long)r; c->rx_n++; } return r; }
static int c_peer(void *ctx, const uint8_t ip[4]) { counted_t *c = ctx; return c->inner.set_peer ? c->inner.set_peer(c->inner.ctx, ip) : 0; }
static uint32_t c_now(void *ctx) { counted_t *c = ctx; return c->inner.now_ms(c->inner.ctx); }
static void c_sleep(void *ctx, uint32_t ms) { counted_t *c = ctx; if (c->inner.sleep_ms) c->inner.sleep_ms(c->inner.ctx, ms); }

static double now_s(void)
{ struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9; }

int main(int argc, char **argv)
{
    static pacman_t g;
    static uint8_t tx[HD_MIN_TX_BUF + 64], rx[HD_MIN_RX_BUF + 64], work[HD_FILE_OVERHEAD + PM_FB_BYTES + 64];
    const char *ip = NULL;
    unsigned port = 6101, w = 32, h = 16, seed = 1, frames = 0, min_ms = 0, n = 0, fails = 0;
    int keys = 0, quit = 0, i, r;
    hd_posix_t px; counted_t ct; hd_transport_t t; hd_client_t c; hd_device_t dev;
    double t0, tl;

    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--ip") && i + 1 < argc) ip = argv[++i];
        else if (!strcmp(argv[i], "--port") && i + 1 < argc) port = (unsigned)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--size") && i + 1 < argc) sscanf(argv[++i], "%ux%u", &w, &h);
        else if (!strcmp(argv[i], "--seed") && i + 1 < argc) seed = (unsigned)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--frames") && i + 1 < argc) frames = (unsigned)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--min-ms") && i + 1 < argc) min_ms = (unsigned)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--keys")) keys = 1;
        else { fprintf(stderr, "usage: pacman_card --ip <card> [--port N] [--size WxH] [--keys] [--frames N] [--min-ms N]\n"); return 2; }
    }
    if (!ip) { fprintf(stderr, "--ip required\n"); return 2; }
    if (pm_init(&g, w, h, seed)) { fprintf(stderr, "unsupported size\n"); return 2; }
    if (hd_posix_udp_open(&px, &ct.inner, ip, (uint16_t)port, 0, 0) != HD_OK) { fprintf(stderr, "cannot open socket\n"); return 1; }
    ct.tx_b = ct.rx_b = ct.tx_n = ct.rx_n = 0;
    t.ctx = &ct; t.send = c_send; t.recv = c_recv; t.set_peer = c_peer; t.now_ms = c_now; t.sleep_ms = c_sleep;
    hd_client_init(&c, &t, tx, sizeof tx, rx, sizeof rx, (uint32_t)time(NULL));
    c.timeout_ms = 1500; c.retries = 3;
    r = hd_discover(&c, &dev, 1, 1500);
    if (r != 1) { fprintf(stderr, "no card answered at %s:%u (%d)\n", ip, port, r); return 1; }
    hd_client_select(&c, &dev);
    fprintf(stderr, "card found, streaming %ux%u%s\n", w, h, keys ? " (keyboard)" : " (auto-play)");
    if (keys && pm_term_raw() == 0) atexit(pm_term_restore);
    ct.tx_b = ct.rx_b = ct.tx_n = ct.rx_n = 0;
    t0 = tl = now_s();
    while (!quit && (!frames || n < frames)) {
        hd_program_t p;
        pm_dir_t in = keys ? pm_term_poll(0, &quit) : pm_ai_input(&g);
        if (keys && g.state >= PM_ST_WIN && in == PM_NONE) in = PM_NONE;
        pm_tick(&g, in);
        memset(&p, 0, sizeof p);
        memcpy(work + HD_FILE_OVERHEAD, g.fb, (size_t)g.stride * g.h);
        p.w = g.w; p.h = g.h; p.effect = HD_FX_STATIC; p.speed = 10; p.hold_s = 3;
        memcpy(p.uuid, "PACMAN-GAME-0001", 16);
        p.bitmap = work + HD_FILE_OVERHEAD; p.bitmap_len = (size_t)g.stride * g.h; p.bitmap_w = g.w;
        r = hd_build_program(work, sizeof work, &p);
        if (r > 0) r = hd_upload_file(&c, 0x5043, work, (size_t)r);
        if (r != HD_OK) { fails++; fprintf(stderr, "frame %u upload failed (%d)\n", n, r); if (fails > 10) return 1; }
        n++;
        if (now_s() - tl >= 2.0 || (frames && n == frames)) {
            double el = now_s() - t0;
            fprintf(stderr, "frames %u  %.2f fps  %lu B sent/frame in %.1f pkts, %lu B recv/frame  score %u\n", n, n / el,
                    ct.tx_b / n, (double)ct.tx_n / n, ct.rx_b / n, (unsigned)g.score);
            tl = now_s();
        }
        if (min_ms) { struct timespec ts = {0, (long)min_ms * 1000000L}; nanosleep(&ts, NULL); }
    }
    hd_posix_close(&px);
    return 0;
}
