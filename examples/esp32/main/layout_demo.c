#include "layout_demo.h"

int layout_demo_init(layout_demo_t *d, uint16_t w, uint16_t h, const char *title, const char *message)
{
    size_t n = 0;
    if (!d || w < 32 || h < 16) return HD_ERR_ARG;
    d->seg[n] = hd_seg_fixed(0, 0, w, 8, title);
    d->seg[n].align = HD_ALIGN_CENTER;
    n++;
    if (w >= 64) {
        d->seg[n] = hd_seg_scroll(0, 8, (uint16_t)(w / 2), 8, message);
        n++;
        d->seg[n] = hd_seg_live((uint16_t)(w / 2), 8, (uint16_t)(w - w / 2), 8, "{}C", d->live_buf, sizeof d->live_buf);
    } else {
        d->seg[n] = hd_seg_live(0, 8, w, 8, "T={}C", d->live_buf, sizeof d->live_buf);
    }
    d->live = &d->seg[n];
    d->live->vdecimals = 1;
    d->live->align = HD_ALIGN_CENTER;
    n++;
    if (hd_layout_init(&d->layout, w, h, d->seg, n, d->work, sizeof d->work) != HD_OK) return HD_ERR_ARG;
    d->layout.min_interval_ms = 2000;   /* each update re-uploads the whole screen: do not go below ~1 s */
    return HD_OK;
}

int layout_demo_tick(layout_demo_t *d, hd_client_t *c, double temperature_c)
{
    int r = hd_layout_set_float(&d->layout, d->live, temperature_c);   /* 1 = text changed, 0 = same */
    if (r < 0) return r;
    return hd_layout_push(&d->layout, c);                              /* sends only if changed + due */
}

double layout_demo_fake_sensor(unsigned seconds)
{
    unsigned k = seconds % 20;
    return 20.0 + 0.3 * (double)(k < 10 ? k : 20 - k);
}
