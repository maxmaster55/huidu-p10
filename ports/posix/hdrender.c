/* hdrender: preview text rendering as ASCII art (no card needed).
 *   hdrender [-f 7|8|12|16] [-d auto|ltr|rtl] [-s scale] [-m] "text"
 * -m draws harakat instead of dropping them. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "huidu/hd_render.h"

static int usage(void)
{
    fprintf(stderr, "usage: hdrender [-f 7|8|12|16] [-d auto|ltr|rtl] [-s scale] [-m] text\n");
    return 2;
}

int main(int argc, char **argv)
{
    static uint8_t bits[64 * 1024];
    hd_text_style_t st;
    hd_canvas_t c;
    const hd_font_t *f = &hd_font_unifont16;
    int i, w, h, x, y;

    hd_text_style_default(&st);
    for (i = 1; i < argc - 1; i++) {
        if (!strcmp(argv[i], "-f") && i + 2 < argc) {
            f = hd_font_by_size((hd_font_size_t)atoi(argv[++i]));
            if (!f) return usage();
        } else if (!strcmp(argv[i], "-d") && i + 2 < argc) {
            const char *d = argv[++i];
            st.dir = !strcmp(d, "rtl") ? HD_DIR_RTL : !strcmp(d, "ltr") ? HD_DIR_LTR : HD_DIR_AUTO;
        } else if (!strcmp(argv[i], "-s") && i + 2 < argc) {
            st.scale = (uint8_t)atoi(argv[++i]);
        } else if (!strcmp(argv[i], "-m")) {
            st.marks = HD_MARKS_DRAW;
        } else {
            return usage();
        }
    }
    if (i != argc - 1) return usage();
    if (hd_text_measure_ex(f, argv[i], HD_TEXT_NUL, &st, &w, &h) != HD_OK) {
        fprintf(stderr, "text too long (max %d codepoints)\n", HD_TEXT_MAX_CHARS);
        return 1;
    }
    if (hd_canvas_init(&c, bits, sizeof bits, (uint16_t)((w + 8) & ~7), (uint16_t)h, 0) != HD_OK) {
        fprintf(stderr, "text too wide to preview\n");
        return 1;
    }
    hd_text_draw_ex(&c, f, argv[i], HD_TEXT_NUL, 0, 0, &st);
    printf("%s, %dx%d px, base %s\n", f->name, w, h,
           hd_text_base_dir(argv[i], HD_TEXT_NUL) == HD_DIR_RTL ? "rtl" : "ltr");
    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++) putchar((c.bits[y * c.stride + x / 8] >> (7 - x % 8)) & 1 ? '#' : '.');
        putchar('\n');
    }
    return 0;
}
