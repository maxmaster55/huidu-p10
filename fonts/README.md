# Fonts

The card shows pixels, so the library carries its own 1-bpp fonts as `const` C data
(`src/fonts/*.c`, flash on the ESP32, no malloc). Every font is an `hd_font_t`
(`include/huidu/hd_font.h`): sorted codepoint ranges, glyph records (ink box, offset,
advance) and one shared bitmap blob. Glyphs are cropped to their ink and identical
bitmaps are stored once.

| Symbol | Height / baseline | Coverage | Source | Licence | Flash (x86 `size`) |
|---|---|---|---|---|---|
| `hd_font_5x7` | 7 / 7 | ASCII | classic 5x7 (`src/hd_font5x7.c`) | public domain | ~0.6 KB |
| `hd_font_latin8` | 8 / 7 | ASCII + Latin-1 | [Spleen](https://github.com/fcambus/spleen) 2.3.0 `spleen-5x8.bdf` | BSD 2-Clause, `LICENSE-Spleen.txt` | ~3 KB |
| `hd_font_arabic12` | 12 / 9 | ASCII + Latin-1 + Arabic (U+0600-06FF, Forms-B U+FE70-FEFF, Persian/Urdu Forms-A) | Latin: Spleen 2.3.0 `spleen-6x12.bdf`; Arabic: Noto Kufi Arabic 2.102 at 7 px, gaps from Noto Sans Arabic at 8 px (Debian `fonts-noto-core` 20201225-2), FreeType via Pillow, no antialias | BSD 2-Clause + SIL OFL 1.1 (`OFL-1.1.txt`) | ~11 KB |
| `hd_font_unifont16` | 16 / 14 | ASCII + Latin-1 + Arabic (as above) + common punctuation, U+FFFD | [GNU Unifont](https://unifoundry.com/unifont/) 16.0.04 `.hex` | GPL-2.0-or-later with the font embedding exception, or SIL OFL 1.1 (dual; we use it under the OFL) | ~13 KB |

Missing codepoints draw the font's fallback (`?`). Combining marks have advance 0 and are drawn
centred over the previous letter (only with `HD_MARKS_DRAW`). The 12 px Arabic is small
(Arabic needs room for both alef and the descenders of ي/ر in 12 rows), so prefer 16 px on a P10.

## Licences

- **Spleen**: BSD 2-Clause, copyright Frederic Cambus; text in `LICENSE-Spleen.txt`. Binary
  redistribution (firmware) must reproduce the notice in its documentation.
- **Noto Kufi Arabic / Noto Sans Arabic**: copyright 2019-2020 Google LLC / The Noto Project
  Authors, SIL Open Font License 1.1 (`OFL-1.1.txt`). The generated bitmaps are a "Modified Version"
  under the OFL: they may be bundled and embedded with software (including commercially) but not
  sold on their own, and must keep the OFL. "Noto" is a reserved name: the derived fonts are named
  `arabic12`, not Noto.
- **GNU Unifont**: copyright Roman Czyborra, Paul Hardy, Qianqian Fang, Andrew Miller, Johnnie
  Weaver, David Corbett, Nils Moskopp, Rebecca Bettencourt et al.; dual licensed GPL-2.0-or-later
  with the GNU font embedding exception, or SIL OFL 1.1 (since Unifont 13.0.04). Used here under
  the OFL 1.1, so embedding in firmware does not make the firmware GPL.

The library's own code licence is not chosen yet (see the top-level README); these font licences
apply to `src/fonts/*.c` whatever it becomes.

## Making your own font / size / subset

`tools/gen_font.py` (Python 3, stdlib; Pillow with libraqm for TTF/OTF) builds a font from
Unifont `.hex`, BDF bitmap fonts, or TTF/OTF outlines rendered at an exact pixel size without
antialias. Sources are tried in order per codepoint.

```sh
# 16 px with Unifont, only digits and a few letters (tiny):
python3 tools/gen_font.py --name clock16 --height 16 --baseline 14 \
    --src unifont-16.0.04.hex.gz --subset "U+0030-0039,U+003A,U+0660-0669" > clock16.c

# 20 px: Noto Kufi Arabic auto-sized to fit, DejaVu Sans for Latin at 15 px
python3 tools/gen_font.py --name big20 --height 20 --baseline 16 \
    --src NotoKufiArabic-Regular.ttf:size=auto --src DejaVuSans.ttf:size=15 \
    --subset latin,arabic > big20.c
```

Subset presets: `ascii`, `latin1`, `latin`, `arabic`, `punct`, plus `U+XXXX[-YYYY]` items.
Fonts that do not map the Arabic presentation forms (modern Noto) get them drawn from the base
letter with the font's own OpenType joining forms (ZWJ context, needs Pillow built with
libraqm). Then `extern const hd_font_t hd_font_big20;` and pass `&hd_font_big20` to
`hd_text_draw`, or set `hd_text_opts_t.font`.

`sh tools/gen_fonts.sh` regenerates the built-in fonts and `src/hd_unidata.c` (downloads Unifont
and Spleen into `~/.cache/huidu-fonts`, checks their sha256; Noto from `/usr/share/fonts`).
Source sha256:

```
f9c8c7802453f47be02677176aeac2342ee96d354fad7a26cedcce48e68e1d9f  unifont-16.0.04.hex.gz
7b5729aaa8378e9987eccdb98c644180a875dcc22ee7258d8be3791238b87a02  spleen-2.3.0.tar.gz
befb9d07506942ba2a7e0e85c65a24a76792c937d812bc80f1095d0f660cf330  NotoKufiArabic-Regular.ttf
504d7407d86875acf7d04dfaa0fd7524d0b8797723bc4aa18022f29db25b0b6e  NotoSansArabic-Regular.ttf
```
