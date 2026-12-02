#ifndef ARABIC_SCREEN_H
#define ARABIC_SCREEN_H

#include "huidu/hd_client.h"
#include <stdint.h>

int arabic_temp_init(uint16_t w, uint16_t h);
/* humidity < 0 means unknown. */
int arabic_temp_set(hd_client_t *c, double celsius, double humidity);
uint32_t arabic_temp_pass_ms(void);

#endif
