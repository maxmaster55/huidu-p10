/* One-shot HD-W2 marquee: long 16-px chase strip, effect 202, uploaded once. */
#ifndef PACMAN_MARQUEE_H
#define PACMAN_MARQUEE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PM_MQ_W 96
#define PM_MQ_H 16
#define PM_MQ_SPEED 1u          /* fastest encoder-accepted value (0 becomes 10) */
#define PM_MQ_UNITS 8u
#define PM_MQ_UNIT 72u          /* ghost + 3 chomping Pac-Men + dots */
#define PM_MQ_COLS (PM_MQ_UNITS * PM_MQ_UNIT)
#define PM_MQ_H32 32u           /* column-major height = round32(16) */
#define PM_MQ_BM (PM_MQ_COLS * (PM_MQ_H32 / 8u))
#define PM_MQ_FILE_MAX (169u + PM_MQ_BM)

int pm_marquee_build(uint8_t *out, size_t cap); /* file length, or <0 */

#ifdef __cplusplus
}
#endif
#endif
