#!/usr/bin/env python3
"""Generate a 1-bpp hd_font_t C file (include/huidu/hd_font.h) from bitmap
or outline fonts, subset to the codepoints you need.

Sources, in priority order (the first source that has a glyph wins):
  *.hex / *.hex.gz   GNU Unifont hex format (16 rows, 8 or 16 px wide)
  *.bdf              X11 BDF bitmap font
  *.ttf / *.otf      outline font rendered by FreeType through Pillow at an
                     exact pixel size with no antialiasing (needs Pillow)

  python3 tools/gen_font.py --name latin8 --height 8 --baseline 7 \\
      --src spleen-5x8.bdf --subset latin > src/fonts/hd_font_latin8.c

  python3 tools/gen_font.py --name my20 --height 20 --baseline 16 \\
      --src "NotoKufiArabic-Regular.ttf:size=auto" --src DejaVuSans.ttf:size=15 \\
      --subset latin,arabic,U+20AC > my20.c

Source options (after ':' separated by ':'): size=N|auto (TTF pixel size;
auto = largest size whose core letters and digits fit the line), dy=N (shift
down; with size=auto the default centres the letters in the line), subset=
(restrict this source to these codepoints).
Subset presets: ascii, latin1, latin, arabic, punct (tools/hd_unicode.py);
plus U+XXXX or U+XXXX-YYYY items. Combining marks get advance 0 and are
centred (the renderer puts them over the previous letter). Glyphs are
cropped to their ink box; identical bitmaps are stored once. Stdlib only,
except Pillow for TTF/OTF sources.
"""
import argparse
import gzip
import os
import sys
import unicodedata

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hd_unicode as U  # noqa: E402


class Glyph:
    """rows: list of lists of 0/1 (ink box), x/y: offset of the ink box from
    the pen / line top, adv: advance. Empty glyph -> rows == []."""

    def __init__(self, rows, x, y, adv):
        self.rows, self.x, self.y, self.adv = rows, x, y, adv


def crop(rows, x0, y0):
    """Crop a full cell bitmap to its ink box; returns (rows, x, y)."""
    ys = [i for i, r in enumerate(rows) if any(r)]
    if not ys:
        return [], 0, 0
    xs = [j for r in rows for j, v in enumerate(r) if v]
    a, b = min(xs), max(xs) + 1
    return [r[a:b] for r in rows[ys[0]:ys[-1] + 1]], x0 + a, y0 + ys[0]


# ---- source readers: each returns {cp: Glyph} with y relative to the baseline
# (y = -k means the ink box starts k rows above the baseline).

def read_hex(path, opts):
    op = gzip.open if path.endswith(".gz") else open
    out = {}
    with op(path, "rt") as fh:
        for line in fh:
            cps, _, data = line.strip().partition(":")
            if not data:
                continue
            cp = int(cps, 16)
            w = len(data) * 4 // 16
            rows = []
            for r in range(16):
                bits = int(data[r * w // 4:(r + 1) * w // 4], 16)
                rows.append([(bits >> (w - 1 - c)) & 1 for c in range(w)])
            ink, x, y = crop(rows, 0, -14)   # Unifont baseline: 14 rows from the top
            out[cp] = Glyph(ink, x, y, w)
    return out


def read_bdf(path, opts):
    out = {}
    with open(path, "rt", encoding="latin-1") as fh:
        lines = fh.read().splitlines()
    i = 0
    while i < len(lines):
        if not lines[i].startswith("STARTCHAR"):
            i += 1
            continue
        enc = adv = None
        bbx = (0, 0, 0, 0)
        rows = []
        i += 1
        while not lines[i].startswith("ENDCHAR"):
            t = lines[i].split()
            if t and t[0] == "ENCODING":
                enc = int(t[1])
            elif t and t[0] == "DWIDTH":
                adv = int(t[1])
            elif t and t[0] == "BBX":
                bbx = tuple(int(v) for v in t[1:5])
            elif t and t[0] == "BITMAP":
                w = bbx[0]
                i += 1
                while not lines[i].startswith("ENDCHAR"):
                    bits = int(lines[i], 16)
                    nb = len(lines[i]) * 4
                    rows.append([(bits >> (nb - 1 - c)) & 1 for c in range(w)])
                    i += 1
                break
            i += 1
        if enc is not None and enc >= 0:
            w, h, bx, by = bbx
            ink, x, y = crop(rows, bx, -(by + h))
            out[enc] = Glyph(ink, x, y, adv if adv is not None else w)
        i += 1
    return out


def read_ttf(path, opts, cps, cell_h, baseline):
    try:
        from PIL import Image, ImageDraw, ImageFont
    except ImportError:
        raise SystemExit("TTF/OTF sources need Pillow (pip install pillow)")

    def render(size):
        font = ImageFont.truetype(path, size)
        ascent, _ = font.getmetrics()
        def raster(ch):
            l, t, r, b = font.getbbox(ch)
            adv = int(round(font.getlength(ch)))
            if r <= l or b <= t:
                return [], 0, 0, adv
            pad = 4
            img = Image.new("1", (r - l + 2 * pad, b - t + 2 * pad), 0)
            d = ImageDraw.Draw(img)
            d.fontmode = "1"
            d.text((pad - l, pad - t), ch, font=font, fill=1)
            px = img.load()
            rows = [[1 if px[c, rr] else 0 for c in range(img.width)] for rr in range(img.height)]
            ink, x, y = crop(rows, l - pad, t - pad - ascent)
            return ink, x, y, adv
        notdef = raster("\U0010FFFD")  # .notdef fingerprint: a codepoint no font maps

        def has(ch):
            return raster(ch)[:3] != notdef[:3]

        out = {}
        for cp in cps:
            ch = chr(cp)
            g = raster(ch)
            if g[:3] == notdef[:3] and unicodedata.category(ch) != "Zs":
                # Modern fonts often leave Arabic presentation forms unmapped:
                # draw the base letter(s) in that form with ZWJ context instead
                # (needs Pillow with libraqm for OpenType shaping).
                text = presentation_context(cp)
                if not text or not RAQM or not all(has(c) for c in text if c != ZWJ):
                    continue
                g = raster(text)
            out[cp] = Glyph(g[0], g[1], g[2], g[3])
        return out

    from PIL import features
    RAQM = features.check("raqm")
    size = opts.get("size", "auto")
    if size != "auto":
        return render(int(size))
    best = None
    for s in range(4, 4 * cell_h):
        got = render(s)
        boxes = [(g.y, g.y + len(g.rows)) for cp, g in got.items() if g.rows and fit_relevant(cp)]
        if not boxes:
            continue
        top, bottom = min(b[0] for b in boxes), max(b[1] for b in boxes)
        if "dy" in opts:
            dy = int(opts["dy"])
            ok = -baseline <= top + dy and bottom + dy <= cell_h - baseline
        else:
            # choose the shift that centres the letters' extent in the line
            ok = bottom - top <= cell_h
            dy = -baseline - top + (cell_h - (bottom - top)) // 2
        if ok:
            best = (s, got, dy)
        elif best:
            break
    if not best:
        raise SystemExit(f"{path}: no pixel size fits a {cell_h} px line")
    sys.stderr.write(f"{os.path.basename(path)}: size=auto -> {best[0]} px, dy={best[2]}\n")
    opts["dy"] = str(best[2])
    return best[1]


ZWJ = "\u200d"


def presentation_context(cp):
    """Text that shapes to presentation form cp: base letters + ZWJ."""
    d = unicodedata.decomposition(chr(cp))
    if not d.startswith("<"):
        return None
    tag, _, rest = d.partition(" ")
    base = "".join(chr(int(x, 16)) for x in rest.split())
    return {"<isolated>": base, "<final>": ZWJ + base, "<initial>": base + ZWJ,
            "<medial>": ZWJ + base + ZWJ}.get(tag)


def fit_relevant(cp):
    """Glyphs that must fit the line for size=auto: Latin letters, digits and
    the basic Arabic letters/forms (rare extended letters, ornaments, marks
    and symbols may be clipped; the generator reports them)."""
    core = cp < 0x0250 or 0x0621 <= cp <= 0x064A or 0x0660 <= cp <= 0x0669 or 0xFE70 <= cp <= 0xFEFF
    return core and unicodedata.category(chr(cp))[0] in "LN"


def is_mark(cp):
    return unicodedata.category(chr(cp)) in ("Mn", "Me")


def parse_src(spec):
    path, *rest = spec.split(":")
    opts = {}
    for kv in rest:
        k, _, v = kv.partition("=")
        opts[k] = v
    return path, opts


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--name", required=True, help="C symbol suffix: hd_font_<name>")
    ap.add_argument("--height", type=int, required=True, help="line height in pixels")
    ap.add_argument("--baseline", type=int, required=True, help="rows from the line top to the baseline")
    ap.add_argument("--src", action="append", required=True, help="font source (see above), repeatable")
    ap.add_argument("--subset", default="latin", help="codepoints (presets and U+ ranges, comma separated)")
    ap.add_argument("--fallback", default="?", help="glyph drawn for missing codepoints")
    ap.add_argument("--note", action="append", default=[], help="extra line for the file header (licence)")
    a = ap.parse_args()

    want = U.parse_codepoints(a.subset)
    glyphs, origin = {}, {}
    for spec in a.src:
        path, opts = parse_src(spec)
        cps = U.parse_codepoints(opts["subset"]) if "subset" in opts else want
        cps = [c for c in cps if c in set(want) and c not in glyphs]
        low = path.lower()
        if low.endswith((".hex", ".hex.gz")):
            got = read_hex(path, opts)
        elif low.endswith(".bdf"):
            got = read_bdf(path, opts)
        elif low.endswith((".ttf", ".otf")):
            got = read_ttf(path, opts, cps, a.height, a.baseline)
        else:
            raise SystemExit(f"unknown font type: {path}")
        dy = int(opts.get("dy", 0))
        for cp in cps:
            if cp in got:
                g = got[cp]
                g.y += a.baseline + dy
                glyphs[cp] = g
                origin[cp] = os.path.basename(path)

    blob, offsets, recs, clipped = bytearray(), {}, [], []
    for cp in sorted(glyphs):
        g = glyphs[cp]
        rows = g.rows
        # clip to the line box
        top = g.y
        if rows and (top < 0 or top + len(rows) > a.height):
            clipped.append(cp)
            lo, hi = max(0, -top), min(len(rows), a.height - top)
            rows = rows[lo:hi]
            top = max(0, top)
            if not rows:
                rows, top = [], 0
        w, h = (len(rows[0]), len(rows)) if rows else (0, 0)
        x, adv = g.x, g.adv
        if is_mark(cp):
            x, adv = -(w // 2), 0
        elif adv <= 0:
            adv = max(1, x + w)
        data = bytearray()
        for r in rows:
            for b in range(0, w, 8):
                v = 0
                for k in range(8):
                    if b + k < w and r[b + k]:
                        v |= 0x80 >> k
                data.append(v)
        key = (bytes(data), w)
        if key not in offsets:
            offsets[key] = len(blob)
            blob += data
        if not (0 <= w <= 255 and 0 <= h <= 255 and -128 <= x <= 127 and 0 <= top <= 127 and 0 <= adv <= 255):
            raise SystemExit(f"U+{cp:04X}: glyph metrics out of range")
        recs.append((cp, offsets[key], w, h, x, top, adv))

    ranges = []
    for i, r in enumerate(recs):
        if ranges and r[0] == ranges[-1][0] + ranges[-1][1] and ranges[-1][1] < 0xFFFF:
            ranges[-1][1] += 1
        else:
            ranges.append([r[0], 1, i])

    missing = [c for c in want if c not in glyphs]
    fb = ord(a.fallback) if a.fallback else 0
    if fb and fb not in glyphs:
        raise SystemExit(f"fallback U+{fb:04X} has no glyph")
    w = sys.stdout.write
    w("/* GENERATED by tools/gen_font.py - do not edit; see fonts/README.md.\n")
    args, skip = [], False
    for x in sys.argv[1:]:
        if skip or x == "--note":
            skip = not skip
            continue
        args.append(os.path.basename(x) if "/" in x else x)
    w(" *   tools/gen_font.py " + " ".join(args) + "\n")
    for n in a.note:
        w(" * " + n + "\n")
    w(" * %d glyphs in %d ranges, %d bitmap bytes; %d requested codepoints missing%s. */\n"
      % (len(recs), len(ranges), len(blob), len(missing),
         ", %d clipped to the line" % len(clipped) if clipped else ""))
    w('#include "huidu/hd_font.h"\n\n')
    w("static const uint8_t BITMAP[%d] = {\n" % max(1, len(blob)))
    for i in range(0, max(1, len(blob)), 16):
        w("    " + " ".join("0x%02X," % v for v in (blob[i:i + 16] or b"\0")) + "\n")
    w("};\n\nstatic const hd_glyph_t GLYPHS[%d] = {\n" % len(recs))
    for cp, off, gw, gh, gx, gy, adv in recs:
        w("    {%u, %u, %u, %d, %d, %u}, /* U+%04X */\n" % (off, gw, gh, gx, gy, adv, cp))
    w("};\n\nstatic const hd_font_range_t RANGES[%d] = {\n" % len(ranges))
    for first, count, gi in ranges:
        w("    {0x%04X, %u, %u},\n" % (first, count, gi))
    w("};\n\nconst hd_font_t hd_font_%s = {\n    \"%s\", %d, %d, 0, %d, RANGES, GLYPHS, BITMAP, 0x%X,\n};\n"
      % (a.name, a.name, a.height, a.baseline, len(ranges), fb))
    if missing:
        sys.stderr.write("%s: %d codepoints without a glyph, e.g. %s\n"
                         % (a.name, len(missing), " ".join("U+%04X" % c for c in missing[:12])))
    if clipped:
        sys.stderr.write("%s: %d glyphs clipped to the line: %s\n"
                         % (a.name, len(clipped), " ".join("U+%04X" % c for c in clipped[:12])))


if __name__ == "__main__":
    main()
