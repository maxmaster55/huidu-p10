/* Arabic shaping without HarfBuzz: contextual forms from the joining type
 * of each letter (U+0621..U+064A + a few Persian/Urdu letters), mandatory
 * lam-alef ligatures, transparent marks, tatweel. Output = presentation-form
 * codepoints, still in logical order. Tables: src/hd_unidata.c. */
#include "huidu/hd_render.h"
#include "hd_unidata.h"

enum { JT_U, JT_R, JT_D, JT_C, JT_T };

static const hd_arabic_forms_t *forms_of(uint32_t cp)
{
    size_t lo = 0, hi = hd_narabic_forms;
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        if (hd_arabic_forms[mid].base < cp) lo = mid + 1;
        else hi = mid;
    }
    return lo < hd_narabic_forms && hd_arabic_forms[lo].base == cp ? &hd_arabic_forms[lo] : NULL;
}

static int joining_type(uint32_t cp)
{
    const hd_arabic_forms_t *f;
    if (cp == 0x0640 || cp == 0x200D) return JT_C;          /* tatweel, ZWJ */
    if (cp < 0x0300) return JT_U;
    f = forms_of(cp);
    if (f) return f->init && f->med && f->fin ? JT_D : f->fin ? JT_R : JT_U;
    if (hd_in_ranges(hd_transparent_ranges, hd_ntransparent, cp)) return JT_T;
    return JT_U;                                            /* incl. letters we cannot shape */
}

static int joins_left(int jt) { return jt == JT_D || jt == JT_C; }             /* to the next letter */
static int joins_right(int jt) { return jt == JT_D || jt == JT_R || jt == JT_C; } /* to the previous */

static int lam_alef_index(uint32_t alef)
{
    int i;
    for (i = 0; i < 4; i++)
        if (hd_lam_alef[i][0] == alef) return i;
    return -1;
}

size_t hd_arabic_shape(uint32_t *cps, size_t n, unsigned marks)
{
    size_t i, w = 0, skip = (size_t)-1;
    int prev_jt = JT_U; /* joining type of the previous non-transparent char (original) */

    if (!cps) return 0;
    for (i = 0; i < n; i++) {
        uint32_t cp = cps[i], out = cp;
        int jt = joining_type(cp);
        size_t k;
        int next_jt = JT_U, jprev, jnext;

        if (i == skip) { prev_jt = JT_R; continue; }          /* alef eaten by lam-alef */
        if (jt == JT_T) {
            if (marks == HD_MARKS_DROP && hd_in_ranges(hd_arabic_mark_ranges, hd_narabic_marks, cp)) continue;
            cps[w++] = cp;
            continue;
        }
        for (k = i + 1; k < n; k++) {                         /* next non-transparent */
            next_jt = joining_type(cps[k]);
            if (next_jt != JT_T) break;
        }
        if (k >= n) next_jt = JT_U;
        jprev = joins_left(prev_jt) && joins_right(jt);
        jnext = joins_left(jt) && joins_right(next_jt);

        if (cp == 0x0644 && k < n && lam_alef_index(cps[k]) >= 0) {
            out = hd_lam_alef[lam_alef_index(cps[k])][jprev ? 2 : 1];
            skip = k;
        } else {
            const hd_arabic_forms_t *f = forms_of(cp);
            if (f) {
                uint32_t fin = f->fin ? f->fin : f->isol;
                if (jprev && jnext) out = f->med ? f->med : fin;
                else if (jprev) out = fin;
                else if (jnext) out = f->init ? f->init : f->isol;
                else out = f->isol ? f->isol : cp;
            }
        }
        prev_jt = jt;
        cps[w++] = out;
    }
    return w;
}
