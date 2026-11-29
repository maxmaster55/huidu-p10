/* Simplified Unicode bidi (UAX #9) for one line of one paragraph: weak
 * types W1-W7, neutrals N1-N2, implicit levels I1-I2, then L1 (trailing
 * whitespace), L2 (reversal), L3 (marks stay after their base) and L4
 * (bracket mirroring). Not supported: explicit embeddings, overrides and
 * isolates (X1-X10; those controls are ignored like BN), bracket pairs
 * (N0), multiple paragraphs. Enough for mixed Arabic + Latin/digits signs. */
#include "huidu/hd_render.h"

#include <string.h>

#include "hd_unidata.h"

/* levels[] packs the working class (bits 0-4) and the level (bits 5-6). */
#define CLS(i) (levels[i] & 0x1Fu)
#define LVL(i) (levels[i] >> 5)
#define SET_CLS(i, c) (levels[i] = (uint8_t)((levels[i] & 0xE0u) | (unsigned)(c)))
#define SET_LVL(i, l) (levels[i] = (uint8_t)((levels[i] & 0x1Fu) | ((unsigned)(l) << 5)))

hd_bidi_class_t hd_bidi_class(uint32_t cp)
{
    size_t lo = 0, hi = hd_bidi_nruns;
    if (cp > 0x10FFFF) return HD_BC_L;
    while (hi - lo > 1) {                     /* last run with start <= cp */
        size_t mid = (lo + hi) / 2;
        if ((hd_bidi_runs[mid] >> 5) <= cp) lo = mid;
        else hi = mid;
    }
    return (hd_bidi_class_t)(hd_bidi_runs[lo] & 0x1Fu);
}

int hd_in_ranges(const uint16_t (*r)[2], size_t n, uint32_t cp)
{
    size_t lo = 0, hi = n;
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        if (r[mid][1] < cp) lo = mid + 1;
        else hi = mid;
    }
    return lo < n && r[lo][0] <= cp && cp <= r[lo][1];
}

int hd_is_invisible(uint32_t cp)
{
    hd_bidi_class_t c;
    if (cp < 0x20 || (cp >= 0x7F && cp < 0xA0)) return 1;
    c = hd_bidi_class(cp);
    return c == HD_BC_BN || cp == 0x200C || cp == 0x200D || cp == 0x200E || cp == 0x200F || cp == 0x061C;
}

static uint32_t mirror(uint32_t cp)
{
    static const uint16_t pairs[][2] = {
        {'(', ')'}, {'<', '>'}, {'[', ']'}, {'{', '}'}, {0x00AB, 0x00BB}, {0x2039, 0x203A},
        {0x2045, 0x2046}, {0x207D, 0x207E}, {0x208D, 0x208E}, {0x2264, 0x2265},
        {0xFE59, 0xFE5A}, {0xFE5B, 0xFE5C}, {0xFE5D, 0xFE5E}, {0xFF08, 0xFF09},
        {0xFF1C, 0xFF1E}, {0xFF3B, 0xFF3D}, {0xFF5B, 0xFF5D},
    };
    size_t i;
    for (i = 0; i < sizeof pairs / sizeof pairs[0]; i++) {
        if (cp == pairs[i][0]) return pairs[i][1];
        if (cp == pairs[i][1]) return pairs[i][0];
    }
    return cp;
}

static int is_strong_r(unsigned c) { return c == HD_BC_R || c == HD_BC_AL; }

hd_dir_t hd_text_base_dir(const char *utf8, size_t len)
{
    size_t pos = 0;
    if (!utf8) return HD_DIR_LTR;
    if (len == HD_TEXT_NUL) len = strlen(utf8);
    while (pos < len && utf8[pos]) {
        uint32_t cp;
        hd_bidi_class_t c;
        pos += hd_utf8_decode(utf8 + pos, len - pos, &cp);
        c = hd_bidi_class(cp);
        if (c == HD_BC_L) return HD_DIR_LTR;
        if (is_strong_r(c)) return HD_DIR_RTL;
    }
    return HD_DIR_LTR;
}

static void reverse(uint32_t *cps, uint8_t *levels, size_t a, size_t b) /* [a, b) */
{
    while (a + 1 < b) {
        uint32_t t = cps[a]; uint8_t l = levels[a];
        b--;
        cps[a] = cps[b]; cps[b] = t;
        levels[a] = levels[b]; levels[b] = l;
        a++;
    }
}

/* Strong direction (HD_BC_L or HD_BC_R) for neutral resolution; EN/AN count as R. */
static unsigned strong_dir(unsigned c)
{
    return c == HD_BC_L ? HD_BC_L : (c == HD_BC_R || c == HD_BC_EN || c == HD_BC_AN) ? HD_BC_R : 99u;
}

hd_dir_t hd_bidi_reorder(uint32_t *cps, uint8_t *levels, size_t n, hd_dir_t dir)
{
    size_t i, j;
    unsigned base, sos, prev, last_strong, maxl = 0;

    if (!cps || !levels || !n) return dir == HD_DIR_RTL ? HD_DIR_RTL : HD_DIR_LTR;
    for (i = 0; i < n; i++) levels[i] = (uint8_t)hd_bidi_class(cps[i]);

    /* P2/P3: base level */
    if (dir == HD_DIR_AUTO) {
        base = 0;
        for (i = 0; i < n; i++) {
            if (CLS(i) == HD_BC_L) break;
            if (is_strong_r(CLS(i))) { base = 1; break; }
        }
    } else {
        base = dir == HD_DIR_RTL ? 1u : 0u;
    }
    sos = base ? HD_BC_R : HD_BC_L;

    /* W1: NSM (and ignored BN/explicit controls) take the previous class */
    prev = sos;
    for (i = 0; i < n; i++) {
        if (CLS(i) == HD_BC_NSM || CLS(i) == HD_BC_BN) SET_CLS(i, prev);
        else prev = CLS(i);
    }
    /* W2: EN after AL -> AN; W3: AL -> R */
    last_strong = sos;
    for (i = 0; i < n; i++) {
        unsigned c = CLS(i);
        if (c == HD_BC_L || c == HD_BC_R || c == HD_BC_AL) last_strong = c;
        else if (c == HD_BC_EN && last_strong == HD_BC_AL) SET_CLS(i, HD_BC_AN);
    }
    for (i = 0; i < n; i++)
        if (CLS(i) == HD_BC_AL) SET_CLS(i, HD_BC_R);
    /* W4: single ES/CS between numbers */
    for (i = 1; i + 1 < n; i++) {
        unsigned a = CLS(i - 1), c = CLS(i), b = CLS(i + 1);
        if (c == HD_BC_ES && a == HD_BC_EN && b == HD_BC_EN) SET_CLS(i, HD_BC_EN);
        else if (c == HD_BC_CS && a == b && (a == HD_BC_EN || a == HD_BC_AN)) SET_CLS(i, a);
    }
    /* W5: ET sequences next to EN -> EN */
    for (i = 0; i < n; i++) {
        if (CLS(i) != HD_BC_ET) continue;
        for (j = i; j < n && CLS(j) == HD_BC_ET; j++) {}
        if ((i > 0 && CLS(i - 1) == HD_BC_EN) || (j < n && CLS(j) == HD_BC_EN)) {
            size_t k;
            for (k = i; k < j; k++) SET_CLS(k, HD_BC_EN);
        }
        i = j - 1;
    }
    /* W6: other separators/terminators -> ON; W7: EN after L -> L */
    last_strong = sos;
    for (i = 0; i < n; i++) {
        unsigned c = CLS(i);
        if (c == HD_BC_ES || c == HD_BC_ET || c == HD_BC_CS) SET_CLS(i, HD_BC_ON);
        else if (c == HD_BC_L || c == HD_BC_R) last_strong = c;
        else if (c == HD_BC_EN && last_strong == HD_BC_L) SET_CLS(i, HD_BC_L);
    }
    /* N1/N2: neutral runs take the surrounding direction if both sides agree */
    for (i = 0; i < n; i++) {
        unsigned before, after, d;
        size_t k;
        if (strong_dir(CLS(i)) != 99u) continue;
        for (j = i; j < n && strong_dir(CLS(j)) == 99u; j++) {}
        before = i > 0 ? strong_dir(CLS(i - 1)) : sos;
        after = j < n ? strong_dir(CLS(j)) : sos; /* eos = base direction */
        d = before == after ? before : (base ? HD_BC_R : HD_BC_L);
        for (k = i; k < j; k++) SET_CLS(k, d);
        i = j - 1;
    }
    /* I1/I2: implicit levels */
    for (i = 0; i < n; i++) {
        unsigned c = CLS(i), l = base;
        if (!base) l = c == HD_BC_R ? 1u : (c == HD_BC_AN || c == HD_BC_EN) ? 2u : 0u;
        else l = (c == HD_BC_L || c == HD_BC_EN || c == HD_BC_AN) ? 2u : 1u;
        SET_LVL(i, l);
    }
    /* L1: trailing whitespace (and before segment separators) -> base level */
    {
        int tail = 1;
        for (i = n; i-- > 0;) {
            hd_bidi_class_t c = hd_bidi_class(cps[i]);
            if (c == HD_BC_S || c == HD_BC_B) { SET_LVL(i, base); tail = 1; continue; }
            if (tail && (c == HD_BC_WS || c == HD_BC_BN)) { SET_LVL(i, base); continue; }
            tail = 0;
        }
    }
    /* L4 before reordering (needs the levels in logical order) */
    for (i = 0; i < n; i++) {
        if (LVL(i) & 1u) cps[i] = mirror(cps[i]);
        if (LVL(i) > maxl) maxl = LVL(i);
    }
    /* L2: reverse runs from the highest level down to the lowest odd level */
    {
        unsigned lev;
        for (lev = maxl; lev >= 1; lev--) {
            for (i = 0; i < n; i++) {
                if (LVL(i) < lev) continue;
                for (j = i; j < n && LVL(j) >= lev; j++) {}
                reverse(cps, levels, i, j);
                i = j - 1;
            }
        }
    }
    /* L3: in reversed (odd) runs a mark now precedes its base: put it back after */
    for (i = 0; i < n; i++) {
        if (!(LVL(i) & 1u) || hd_bidi_class(cps[i]) != HD_BC_NSM) continue;
        for (j = i; j < n && LVL(j) == LVL(i) && hd_bidi_class(cps[j]) == HD_BC_NSM; j++) {}
        if (j < n && LVL(j) == LVL(i)) {                /* cps[j] is the base: rotate it to i */
            uint32_t b = cps[j]; uint8_t bl = levels[j];
            size_t k;
            for (k = j; k > i; k--) { cps[k] = cps[k - 1]; levels[k] = levels[k - 1]; }
            cps[i] = b; levels[i] = bl;
            i = j;
        }
    }
    return base ? HD_DIR_RTL : HD_DIR_LTR;
}
