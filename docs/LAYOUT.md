# Layout layer: fixed / scrolling / live text (`hd_layout.h`)

> Hardware-untested, like the rest of the library. Tags: **VERIFIED** = read in the LedArt
> decompile (`max-l5:~/re/ledart/jadx/sources`) or covered by a byte-exact test here;
> **INFERRED** = plausible, needs a capture from a real card.

## 1. Fast path research: can the card update one area / one value by itself?

Question: is there a real-time / instant / dynamic / variable area, so that a changing value
costs one small packet instead of a whole-program upload?

**Finding: no. The only way to change what an area shows is to upload the whole program file.**

| Candidate | What it is (evidence) | Usable for host-pushed values? |
|---|---|---|
| `INIT/SEND/END_SEND_REAL_FILE` 0x18/0x19/0x1A | **VERIFIED** (`N3/C1079e.java`, class used by `FirmwareUpgradeService`): same 3-step chunked upload as 0x02-0x04 but the payload is the **firmware image** (`.bfu`/`.bin`, XOR'd with a key byte, `INIT` = 47-byte header with chunk counts). Despite the name it has nothing to do with a real-time text area. LedArt has no other caller. | No (firmware upgrade; do not touch) |
| `COUNTING_TIMING` 0x24 | **VERIFIED** (`N3/p.java:c`): 11-byte payload `0B <op> 00*9`, op = start/pause/continue/stop/reset of the card's own **counter/timer widget** (`CountTimeType`). No value field. | No (controls the card's autonomous timer) |
| `Count` area (item type 56) | **VERIFIED** (`Y0/m.r`): card renders a counter itself: start, end, step, decimals, up/down. Runs on the card's clock; nothing is fed from outside. | No |
| `Clock` / `Time` area (type 50 / 0x32 ...) | **VERIFIED** (`Y0/m.p`, `A`): the card renders date/time/week from its RTC (`SET_TIME` 0x14). Analog or digital. The program holds the font bitmaps for digits; the card composes them. | Only for the time of day (not implemented here) |
| `TemperatureHumidity` area (type 53) | **VERIFIED** (`Y0/m.y`): `hardwareType` selects the card's own sensor input (DHT-style probe on the card), plus unit and a correction offset. The reading comes from the card's sensor, not from the network. | No: cannot be fed an ESP32 reading |
| `SET_SPECIFIED_PARAM` 0x27, `SET_PLAY_MODE` 0x26, `CHANGE_PROGRAM_INDEX` 0x17 | settings / program switching; no text content | Not text. 0x17 could switch between pre-uploaded programs (see below) |
| HD2018 | `re/notes-hd2018.md` lists 0x18-0x1A as "realtime area" only by the builder name; same wire format as LedArt's firmware use. No dynamic/variable area anywhere in LedArt (`grep dynamic/variable/realtime` finds only cloud UI code). | No |

So there is **no** per-area update, no variable slot and no real-time text channel on the
HD-W2 simple-colour path (INFERRED for the firmware itself; VERIFIED for what both apps can
send). `hd_layout_push()` therefore re-uploads **one program file holding all areas** (FILE_START,
FILE_DATA x n, FILE_END; PROTOCOL.md 7.1). Consequences:

* An update costs the whole screen, even if only one digit changed. The "minimum" is: never send
  when nothing changed, coalesce bursts, one file for all areas.
* INFERRED: the card restarts the program after FILE_END, so **scrolling areas restart from the
  left** on every update. Mixed screens should update rarely (seconds), not at animation rates.
* INFERRED: each upload writes the card's SPI flash (the file is stored, LedArt caps it at
  1 MiB for the W2). Frequent updates wear it; hence a rate limit with a 2 s default.
* Not explored (needs hardware): a second program in the same file or `CHANGE_PROGRAM_INDEX`
  (0x17) to flip between pre-uploaded variants, e.g. 0..9 digit pages. It would turn a counter
  into a 1-frame update, but needs a card that accepts several programs and their layout.

### Cost of one update (measured by `tests/test_layout.c` against the fake card)

Wire cost = request bytes only; each frame is acknowledged by a 31-byte reply.
`frames = 2 + ceil(file/1000)`, `bytes = 35 + 35*chunks + file + 33`.

| Screen | File | Frames | Request bytes |
|---|---|---|---|
| 32x16 single static text (`hd_text_build_file`) | 233 B | 3 | 336 B |
| 64x16: fixed 64x8 + scroll "HELLO" 32x8 + live 32x8 (the test screen) | 541 B | 3 | 644 B |
| same with a 60-character scroll message (4 B per column) | ~1860 B | 4 | ~2000 B |

A scrolling area costs `ceil(h/32)*4` bytes per text column (h = 8 or 16 -> 4 B), so long
messages dominate. Two chained P10 (64 px) hold ~10 characters at the 5x7 font; a 60-char
message is ~360 columns = 1.4 kB.

Realistic update rate: link time is `frames` round trips (UDP over Wi-Fi: assume 5-30 ms
each, NOT measured) = roughly 0.1-0.3 s, plus card processing / flash write time (UNKNOWN).
Plan for **one update every >= 2 s** (library default `min_interval_ms = 2000`), and for slow
sensors (temperature, counters) every few seconds. Do not use it for animation or a stopwatch;
use the card's own Count/Clock area for that (not wrapped here).

## 2. API

```c
hd_segment_t seg[3];
char live[24];
uint8_t work[3072];                 // the whole program file lives here; no malloc anywhere
hd_layout_t lay;

seg[0] = hd_seg_fixed (0, 0, 64, 8, "Title");  seg[0].align = HD_ALIGN_CENTER;
seg[1] = hd_seg_scroll(0, 8, 32, 8, "A long message");  seg[1].speed = 10;
seg[2] = hd_seg_live (32, 8, 32, 8, "{}C", live, sizeof live);  seg[2].vdecimals = 1;
hd_layout_init(&lay, 64, 16, seg, 3, work, sizeof work);   // validates, returns HD_OK or <0

hd_layout_set_float(&lay, &seg[2], 23.46);   // 1 = text changed, 0 = identical, <0 error
hd_layout_push(&lay, &client);               // 1 uploaded, 0 nothing to do / waiting, <0 error
```

* `hd_layout_set_value/int/float/str` format into the segment's `buf` and compare with what is
  already there, byte for byte (no hash). Only a real change marks the segment dirty.
* `hd_layout_push` uploads iff something is dirty **and** `min_interval_ms` has passed since the
  last attempt (first upload is immediate). Changes made while waiting are coalesced: one upload
  carries the latest state. A failed upload stays pending and is retried only after the interval
  (no hammering). `hd_layout_wait_ms()` tells the scheduler how long to sleep;
  `hd_layout_push_force()` ignores both checks.
* `hd_layout_render()` builds the file without I/O (used by the tests, usable for a dry run).
* `hd_layout_wire_cost()` gives frames/bytes for a file length.

### Segments

| Field | FIXED | SCROLL | LIVE |
|---|---|---|---|
| `x,y,w,h` | area on the chained panel, must lie inside the screen, areas must not overlap | same | same |
| `text` | UTF-8 | UTF-8 | template with one `{}` slot (any script, e.g. Arabic) |
| `buf, buf_cap` | optional (enables `hd_layout_set_text`) | optional | **required** (formatted text) |
| `align` | START (left for LTR, right for RTL; default), LEFT, CENTER, RIGHT | - | same as FIXED |
| `dir` | `HD_DIR_AUTO` (first strong char; LIVE: from the template) / LTR / RTL | same | same |
| `blink` / `effect` | `blink` = effect 34 (flicker); `effect` = any PROTOCOL.md 7.7 code except 202/203 | - | same |
| `scroll_right`, `speed`, `loops`, `hold_s` | - | 202 left / 203 right; speed default 10 (smaller = faster, INFERRED); `loops` = play count per program cycle (INFERRED) | - |
| `vwidth`, `vdecimals`, `vflags` | - | - | min. width (right aligned), 0..6 decimals, `HD_VF_ZERO`, `HD_VF_ARABIC_DIGITS` (U+0660..) |
| `font`, `scale`, `marks` | NULL font = 5x7 if it covers the text else `hd_font_fit()`; scale 0 = auto | scale auto = fill the height | scale auto fits the template with the slot as `vwidth` (default 4) digits |

Value formatting: ints and floats (rounded half away from zero, no printf, no `-0.0`), strings
(left aligned). NaN/inf/huge floats and "no value yet" show `--`. If the formatted text does not
fit `buf`, `set_value` returns `HD_ERR_BUF` and the old text stays. Only the first `{}` is a slot.

Validation (`hd_layout_init` / `hd_layout_validate`, details in `layout.err_seg` / `err_msg`):
1..`HD_LAYOUT_MAX_SEGS` (8) segments; area inside the screen; no overlap; text/buffer present;
LIVE template has `{}`; font taller than the area; FIXED text wider than its area (use SCROLL);
marquee effect codes only through SCROLL.

### How a screen becomes bytes

One program, `A` areas, one text item (one page) per area (PROTOCOL.md 7.2-7.5; HP area count
= A, offset table 60 + 8A). FIXED/LIVE are row-major pages of width `round32(w + x%32)`; the text
is shifted by `x%32` and aligned inside the area; header content width = rightmost lit column.
SCROLL is a column-major bitmap of height `round32(h)` and `tw+1` columns, effect 202/203.
A one-area layout is **byte-identical** to `hd_text_build_file()` (checked in
`test_render_matches_text_api`). Multi-area files are checked by an independent parser in the
tests and by `tools/fake_device.py` (now multi-area aware) through `hdctl layout`.

**Unverified on hardware:** multi-area programs (the format follows LedArt's serializer, but no
card has accepted one), the 4-byte-per-column scroll height for 8 px areas, how areas whose
x is not a multiple of 32 are cropped, and the restart-on-upload behaviour above.

## 3. Using it

* `hdctl layout fixed,center@0,0,64,8:Title scroll@0,8,32,8:message "live,d=1,right@32,8,32,8:T={}C=23.5"`
  uploads a screen (see `hdctl` usage). Without `@x,y,w,h` the specs become equal-height rows.
* `examples/esp32`: `layout_demo.c` (portable; also run on the host by `test_layout_demo`) and
  `main.c` (`CONFIG_HD_DEMO_LAYOUT`): title + scroller + a value updated every few seconds.
* Fonts, Arabic shaping and bidi come from `hd_render.h` (text-intl); the layout only calls
  `hd_text_measure_ex` / `hd_text_draw_ex` / `hd_text_base_dir` / `hd_font_fit`.
