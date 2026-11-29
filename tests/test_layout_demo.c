/* Runs the ESP32 example's portable layout code (examples/esp32/main/layout_demo.c)
 * against the fake card: it must build, upload once, then only on change. */
#include "fake_card.h"
#include "layout_demo.h"

static layout_demo_t D;

int main(void)
{
    hd_client_t c;
    unsigned sec, uploads = 0, sent_before;
    int r;
    setup(&c);
    CHECK_EQ(layout_demo_init(&D, 64, 16, "Temp", "Hello from ESP32"), HD_OK);
    CHECK_EQ(D.layout.n, 3);
    CHECK_EQ(layout_demo_init(&D, 32, 16, "Temp", "unused"), HD_OK);
    CHECK_EQ(D.layout.n, 2);
    CHECK_EQ(layout_demo_init(&D, 16, 16, "x", "y"), HD_ERR_ARG);
    CHECK_EQ(layout_demo_init(&D, 64, 16, "Temp", "Hello from ESP32"), HD_OK);
    /* 60 simulated seconds, ticking every 3 s */
    for (sec = 0; sec < 60; sec += 3) {
        F.clock = sec * 1000u;
        sent_before = F.sent;
        r = layout_demo_tick(&D, &c, layout_demo_fake_sensor(sec));
        CHECK(r >= 0);
        if (r == 1) { uploads++; CHECK_EQ(F.sent, sent_before + 3); }
        else CHECK_EQ(F.sent, sent_before);
    }
    CHECK(uploads >= 5);
    CHECK_EQ(D.layout.uploads, uploads);
    CHECK(!memcmp(F.file, D.work, F.file_len));
    /* repeating the same reading sends nothing */
    F.clock += 60000;
    sent_before = F.sent;
    r = layout_demo_tick(&D, &c, layout_demo_fake_sensor(57)); CHECK(r >= 0);
    r = layout_demo_tick(&D, &c, layout_demo_fake_sensor(57)); CHECK_EQ(r, 0);
    CHECK(F.sent == sent_before || F.sent == sent_before + 3);
    HD_TEST_DONE();
}
