/* Private Unicode tables (generated: src/hd_unidata.c) and lookups. */
#ifndef HD_UNIDATA_H
#define HD_UNIDATA_H

#include <stddef.h>
#include <stdint.h>

/* Order matches CLASSES in tools/gen_unicode_tables.py. Explicit embedding
 * controls (LRE..PDI) are folded into BN: not supported. */
typedef enum {
    HD_BC_L, HD_BC_R, HD_BC_AL, HD_BC_EN, HD_BC_ES, HD_BC_ET, HD_BC_AN,
    HD_BC_CS, HD_BC_NSM, HD_BC_BN, HD_BC_B, HD_BC_S, HD_BC_WS, HD_BC_ON
} hd_bidi_class_t;

typedef struct {
    uint16_t base, isol, fin, init, med;
} hd_arabic_forms_t;

extern const uint32_t hd_bidi_runs[];
extern const size_t hd_bidi_nruns;
extern const uint16_t hd_transparent_ranges[][2];
extern const size_t hd_ntransparent;
extern const uint16_t hd_arabic_mark_ranges[][2];
extern const size_t hd_narabic_marks;
extern const hd_arabic_forms_t hd_arabic_forms[];
extern const size_t hd_narabic_forms;
extern const uint16_t hd_lam_alef[4][3];

hd_bidi_class_t hd_bidi_class(uint32_t cp);
int hd_in_ranges(const uint16_t (*r)[2], size_t n, uint32_t cp);
/* Codepoint that never renders (controls, BN, ZWJ/ZWNJ, bidi marks). */
int hd_is_invisible(uint32_t cp);

#endif
