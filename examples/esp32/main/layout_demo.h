/* Portable (no ESP-IDF includes) layout demo: fixed title + scrolling message +
 * live value. main.c drives it on the ESP32; tests/test_layout_demo.c runs the
 * same code on the host against the fake card. */
#ifndef LAYOUT_DEMO_H
#define LAYOUT_DEMO_H

#include "huidu/hd_layout.h"

typedef struct {
    hd_layout_t layout;
    hd_segment_t seg[3];
    char live_buf[24];
    uint8_t work[3072];     /* whole program file; a longer scroll message needs ~4 B per text column */
    hd_segment_t *live;     /* the segment updated by layout_demo_tick() */
} layout_demo_t;

/* Panel w x 16. w >= 64: title on top, scroll message bottom-left, live value
 * bottom-right. Narrower panels: title on top, live value below (no scroller). */
int layout_demo_init(layout_demo_t *d, uint16_t w, uint16_t h, const char *title, const char *message);

/* Call as often as you like (e.g. once a second) with the current reading.
 * Returns 1 if the screen was uploaded, 0 if nothing was sent (value unchanged
 * or rate-limited: it is sent by a later call), <0 on error. */
int layout_demo_tick(layout_demo_t *d, hd_client_t *c, double temperature_c);

/* Stand-in for a sensor: a slow triangle wave 20.0 .. 23.0 C driven by a second counter. */
double layout_demo_fake_sensor(unsigned seconds);

#endif
