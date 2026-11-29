/* Host check: marquee file is a valid HC program, effect 202, speed 1. */
#include "pacman_marquee.h"
#include "huidu/hd_text.h"

#include <stdio.h>
#include <stdint.h>
#include <string.h>

int main(int argc, char **argv)
{
    static uint8_t buf[PM_MQ_FILE_MAX + 64];
    const uint8_t *it;
    unsigned speed, play;
    int n = pm_marquee_build(buf, sizeof buf);

    if (n < (int)HD_FILE_OVERHEAD) {
        fprintf(stderr, "build failed %d\n", n);
        return 1;
    }
    if (buf[0] != 'H' || buf[1] != 'C') {
        fprintf(stderr, "not HC\n");
        return 1;
    }
    it = buf + 140; /* HA item at HC 31 + HP 68 + HA 41 */
    if (it[2] != 0x30 || it[22] != HD_FX_MARQUEE_LEFT) {
        fprintf(stderr, "item type/effect %u %u\n", it[2], it[22]);
        return 1;
    }
    play = ((unsigned)it[5] << 8) | it[6];
    speed = ((unsigned)it[24] << 8) | it[25];
    if (speed != PM_MQ_SPEED) {
        fprintf(stderr, "speed %u want %u\n", speed, (unsigned)PM_MQ_SPEED);
        return 1;
    }
    if (argc > 1) {
        FILE *f = fopen(argv[1], "wb");
        if (!f || fwrite(buf, 1, (size_t)n, f) != (size_t)n) {
            fprintf(stderr, "write %s failed\n", argv[1]);
            return 1;
        }
        fclose(f);
    }
    printf("OK bytes=%d chunks=%u cols=%u effect=%u speed=%u play=%u area=96x16 flash-store\n",
           n, (unsigned)((n + 999) / 1000), (unsigned)PM_MQ_COLS, it[22], speed, play);
    return 0;
}
