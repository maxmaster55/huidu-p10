/* UTF-8 decoding with U+FFFD substitution of maximal subparts. */
#include "huidu/hd_render.h"

#include <string.h>

#include "huidu/hd_transport.h"

#define REPL 0xFFFDu

size_t hd_utf8_decode(const char *str, size_t len, uint32_t *cp)
{
    const unsigned char *s = (const unsigned char *)str;
    unsigned b0, need, i;
    unsigned lo = 0x80, hi = 0xBF; /* allowed range of the second byte */
    uint32_t v;

    if (!len) { *cp = REPL; return 0; }
    b0 = s[0];
    if (b0 < 0x80) { *cp = b0; return 1; }
    if (b0 >= 0xC2 && b0 <= 0xDF) { need = 1; v = b0 & 0x1Fu; }
    else if (b0 >= 0xE0 && b0 <= 0xEF) {
        need = 2; v = b0 & 0x0Fu;
        if (b0 == 0xE0) lo = 0xA0;      /* overlong */
        if (b0 == 0xED) hi = 0x9F;      /* surrogates */
    } else if (b0 >= 0xF0 && b0 <= 0xF4) {
        need = 3; v = b0 & 0x07u;
        if (b0 == 0xF0) lo = 0x90;      /* overlong */
        if (b0 == 0xF4) hi = 0x8F;      /* > U+10FFFF */
    } else { *cp = REPL; return 1; }    /* continuation byte, C0/C1, F5..FF */

    for (i = 1; i <= need; i++) {
        unsigned b;
        if (i >= len) { *cp = REPL; return i; }   /* truncated: drop the valid prefix */
        b = s[i];
        if (b < lo || b > hi) { *cp = REPL; return i; }
        lo = 0x80; hi = 0xBF;
        v = (v << 6) | (b & 0x3Fu);
    }
    *cp = v;
    return need + 1;
}

/* Stops at len bytes or at the first NUL byte, whichever comes first. */
int hd_utf8_to_cps(const char *s, size_t len, uint32_t *out, size_t cap)
{
    size_t pos = 0, n = 0;
    if (!s) return HD_ERR_ARG;
    if (len == HD_TEXT_NUL) len = strlen(s);
    while (pos < len && s[pos]) {
        uint32_t cp;
        /* a NUL is never a continuation byte, so decoding stops before it */
        size_t k = hd_utf8_decode(s + pos, len - pos, &cp);
        if (n >= cap && out) return HD_ERR_BUF;
        if (out) out[n] = cp;
        n++;
        pos += k;
    }
    if (n > (size_t)0x7FFFFFFF) return HD_ERR_BUF;
    return (int)n;
}
