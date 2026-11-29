#!/bin/sh
# Regenerate the built-in fonts (src/fonts/*.c) and Unicode tables
# (src/hd_unidata.c). Downloads the font sources into $FONT_CACHE (default
# ~/.cache/huidu-fonts) and checks their sha256. Needs python3 + Pillow (with
# libraqm) for the 12 px font; Noto fonts are taken from $NOTO_DIR.
#   sh tools/gen_fonts.sh
set -eu
cd "$(dirname "$0")/.."
C=${FONT_CACHE:-$HOME/.cache/huidu-fonts}
NOTO=${NOTO_DIR:-/usr/share/fonts/truetype/noto}
mkdir -p "$C" src/fonts

fetch() { # url file sha256
    if [ ! -f "$C/$2" ]; then curl -sSfL --max-time 120 -o "$C/$2.part" "$1" && mv "$C/$2.part" "$C/$2"; fi
    echo "$3  $C/$2" | sha256sum -c --quiet -
}
fetch https://unifoundry.com/pub/unifont/unifont-16.0.04/font-builds/unifont-16.0.04.hex.gz \
    unifont.hex.gz f9c8c7802453f47be02677176aeac2342ee96d354fad7a26cedcce48e68e1d9f
fetch https://github.com/fcambus/spleen/releases/download/2.3.0/spleen-2.3.0.tar.gz \
    spleen.tar.gz 7b5729aaa8378e9987eccdb98c644180a875dcc22ee7258d8be3791238b87a02
mkdir -p "$C/spleen" && tar -xzf "$C/spleen.tar.gz" -C "$C/spleen"
SP=$C/spleen/spleen-2.3.0

python3 tools/gen_unicode_tables.py > src/hd_unidata.c

python3 tools/gen_font.py --name latin8 --height 8 --baseline 7 --src "$SP/spleen-5x8.bdf" --subset latin \
    --note "Source: Spleen 2.3.0 5x8 (c) Frederic Cambus, BSD 2-Clause (fonts/LICENSE-Spleen.txt)." \
    > src/fonts/hd_font_latin8.c

python3 tools/gen_font.py --name arabic12 --height 12 --baseline 9 \
    --src "$SP/spleen-6x12.bdf:subset=latin" \
    --src "$NOTO/NotoKufiArabic-Regular.ttf:size=auto" \
    --src "$NOTO/NotoSansArabic-Regular.ttf:size=8:dy=-1" \
    --subset latin,arabic \
    --note "Sources: Spleen 2.3.0 6x12 (BSD 2-Clause, fonts/LICENSE-Spleen.txt); Noto Kufi Arabic and" \
    --note "Noto Sans Arabic (SIL OFL 1.1, fonts/LICENSE-OFL.txt), rendered by FreeType without antialias." \
    > src/fonts/hd_font_arabic12.c

python3 tools/gen_font.py --name unifont16 --height 16 --baseline 14 --src "$C/unifont.hex.gz" \
    --subset latin,arabic,punct \
    --note "Source: GNU Unifont 16.0.04, dual GPL-2.0-or-later with the font embedding exception /" \
    --note "SIL OFL 1.1 (fonts/LICENSE-OFL.txt, fonts/README.md)." \
    > src/fonts/hd_font_unifont16.c
echo "fonts regenerated"
