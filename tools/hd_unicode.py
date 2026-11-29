"""Unicode data shared by tools/gen_unicode_tables.py and tools/gen_font.py.

Everything is derived from Python's own `unicodedata` module (the Unicode
version of the Python that runs the script), so the C tables and the font
subsets always agree. Stdlib only.
"""
import unicodedata

# Arabic letters whose contextual forms we map. Basic letters U+0621..U+064A
# use Presentation Forms-B (U+FE70..U+FEFF); a few Persian/Urdu letters use
# Presentation Forms-A (U+FB50..U+FDFF).
ARABIC_BASIC = [c for c in range(0x0621, 0x064B) if not 0x063B <= c <= 0x0640]
ARABIC_EXTRA = [0x067E, 0x0686, 0x0698, 0x06A4, 0x06A9, 0x06AF, 0x06BA, 0x06BE, 0x06C1, 0x06CC, 0x06D2]
LAM = 0x0644
ALEFS = [0x0622, 0x0623, 0x0625, 0x0627]

FORMS = ("isolated", "final", "initial", "medial")


def _forms_index():
    """{(form, base tuple): presentation codepoint} over both Forms blocks."""
    idx = {}
    for cp in list(range(0xFB50, 0xFE00)) + list(range(0xFE70, 0xFF00)):
        d = unicodedata.decomposition(chr(cp))
        if not d.startswith("<"):
            continue
        tag, _, rest = d.partition(" ")
        form = tag.strip("<>")
        if form not in FORMS:
            continue
        base = tuple(int(x, 16) for x in rest.split())
        idx.setdefault((form, base), cp)  # keep the first (Forms-B wins for basic letters below)
    return idx


def shaping_table():
    """[(base, isol, fin, init, med)] sorted by base; 0 = form missing."""
    idx = _forms_index()
    # Forms-B first for the basic letters (Forms-A has a few duplicates).
    idx_b = {k: v for k, v in idx.items() if v >= 0xFE70}
    rows = []
    for base in ARABIC_BASIC + ARABIC_EXTRA:
        src = idx_b if base in ARABIC_BASIC else idx
        forms = [src.get((f, (base,)), 0) for f in FORMS]
        if forms[0] or forms[1]:
            rows.append((base, *forms))
    return sorted(rows)


def lam_alef_table():
    """[(alef, isolated ligature, final ligature)]."""
    idx = _forms_index()
    return [(a, idx[("isolated", (LAM, a))], idx[("final", (LAM, a))]) for a in ALEFS]


def joining_type(row):
    """D (dual), R (right) or U from the forms a letter has."""
    _, isol, fin, init, med = row
    if init and med and fin:
        return "D"
    if fin:
        return "R"
    return "U"


def is_transparent(cp):
    """Joining type T: marks and format characters, except ZWNJ/ZWJ."""
    if cp in (0x200C, 0x200D):
        return False
    return unicodedata.category(chr(cp)) in ("Mn", "Me", "Cf")


def arabic_mark(cp):
    """Arabic tashkeel / harakat and Quranic marks (dropped in HD_MARKS_DROP)."""
    return (0x0610 <= cp <= 0x061A or 0x064B <= cp <= 0x065F or cp == 0x0670
            or 0x06D6 <= cp <= 0x06ED) and unicodedata.category(chr(cp)) == "Mn"


# ---- font subset presets -------------------------------------------------

def _rng(a, b):
    return list(range(a, b + 1))


def subset(name):
    """Codepoints of a named subset preset (see fonts/README.md)."""
    if name == "ascii":
        return _rng(0x20, 0x7E)
    if name == "latin1":
        return _rng(0xA0, 0xFF)
    if name == "latin":
        return subset("ascii") + subset("latin1")
    if name == "arabic":
        # Arabic block (letters, harakat, punctuation, Arabic-Indic and extended
        # digits) + Presentation Forms-B + the Forms-A glyphs of ARABIC_EXTRA.
        forms_a = [v for row in shaping_table() if row[0] in ARABIC_EXTRA for v in row[1:] if v]
        return _rng(0x0600, 0x06FF) + _rng(0xFE70, 0xFEFF) + forms_a
    if name == "punct":
        # common typography used on signs
        return [0x2013, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2026, 0x20AC, 0xFFFD]
    raise SystemExit(f"unknown subset preset {name!r}")


def parse_codepoints(spec):
    """'latin,arabic,U+2190-2193,0x41' -> sorted list of assigned codepoints."""
    out = set()
    for part in spec.split(","):
        part = part.strip()
        if not part:
            continue
        if part[0].isalpha() and not part.upper().startswith(("U+", "0X")):
            out.update(subset(part))
            continue
        a, _, b = part.partition("-")
        lo = int(a.upper().replace("U+", "").replace("0X", ""), 16)
        hi = int(b.upper().replace("U+", "").replace("0X", ""), 16) if b else lo
        out.update(range(lo, hi + 1))
    return sorted(c for c in out if unicodedata.category(chr(c)) != "Cn")
