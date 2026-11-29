# huidu-p10

Portable **C99** library for controlling Huidu LED controller cards (target: **HD-W2** driving P10 panels,
single colour, over Wi-Fi/UDP 6101). Built for ESP32 / embedded controllers: no `malloc`, no OS calls in
the core, caller-supplied buffers, I/O through a small transport struct.

> **Status:** protocol from LedArt + HD2018 (`docs/PROTOCOL.md`). **Live on an HD-W2 V7** (model 145, 96×16,
> firmware `HD_W2_0 V5.02.33`): discovery, program upload, Arabic RTL marquee (effect 203), live value updates.
> Defaults: speed **13**, Arabic scrolls **right**, 16 px Unifont, wait `text_width × speed × 4 ms` before
> re-uploading a scrolling line so the previous text can leave the screen.

## Features

| Feature | API | Status |
|---|---|---|
| Discovery (UDP broadcast, GET_PARAMETERS) | `hd_discover` | per spec; reply layout partly inferred |
| Device info (size, model, firmware, name) | `hd_get_info`, `hd_guid_model` | model-in-reply INFERRED |
| Send text to an area (static, or scrolling marquee) | `hd_send_text`, `hd_text_build_file`, `hd_upload_file` | file layout from LedArt; never run on a card |
| UTF-8 text, Arabic shaping, RTL/bidi, fonts 7/8/12/16 px | `hd_text_draw`, `hd_text_measure`, `hd_font_fit` | host-tested (golden bitmaps); see "Arabic, RTL and fonts" |
| Multi-area screens: fixed / scrolling / live-value text, update only on change, rate limited | `hd_layout_*`, `hdctl layout` | see `docs/LAYOUT.md`; no card-side fast path exists, every update re-uploads the file |
| Brightness 0..100 % | `hd_set_brightness` | per spec |
| Screen on/off | `hd_screen_power` | per spec |
| Time sync | `hd_set_time` | per spec (LedArt 14-byte form) |
| Logical screen size | `hd_set_screen_size` | **unverified**; defaults for play mode/screen type inferred |
| Reboot | `hd_reboot` | **unverified**: meaning of `type` unknown |

Not implemented: HD7 session protocol (newer firmware), device lock/password, power schedule,
CJK text (no CJK font shipped; make one with `tools/gen_font.py`), colour (single colour only), `.hds` P10 scan setup.

## Layout

```
include/huidu/   hd_transport.h  hd_proto.h  hd_text.h  hd_client.h  hd_canvas.h  hd_font.h  hd_render.h  hd_layout.h
src/             hd_proto.c (framing/payloads, pure)  hd_text.c (canvas, program file)
                 hd_client.c (session over hd_transport_t)  hd_layout.c (areas, live values, push)
                 hd_utf8.c hd_shape.c hd_bidi.c hd_render.c hd_font.c hd_unidata.c (generated)
src/fonts/       generated fonts (sources and licences: fonts/README.md)
ports/posix/     sockets port + hdctl CLI          ports/esp-idf/  lwIP port
tests/           unit tests (vector driven), fake card
tools/           fake_device.py (UDP fake card), e2e_udp.py, gen_font.py + gen_fonts.sh, gen_unicode_tables.py
examples/esp32/  ESP-IDF project
docs/            PROTOCOL.md, vectors/ (protocol truth), HARDWARE.md
```

## Build and test (host)

```sh
cmake -S . -B build && cmake --build build && ctest --test-dir build --output-on-failure
```

CMake >= 3.19 for the tests (they turn `docs/vectors/*.json` into headers with `string(JSON)`); python3 is
needed for the `e2e_udp` test (real UDP sockets: `hdctl` against `tools/fake_device.py`, an independent
Python implementation of the card side). Use `-DHUIDU_BUILD_TESTS=OFF` to build the library only.

## hdctl

```sh
build/hdctl discover                 # broadcast; lists IP, GUID, model, size, firmware
build/hdctl text "Hello"             # first card found (use -a IP to talk to one card)
build/hdctl -a 192.168.4.1 brightness 40
build/hdctl on | off | time
build/hdctl -s 64x16 text "two P10 side by side"   # override size if discovery lacks it
```

The AP address of the card is not known from the code; join the card's Wi-Fi and use broadcast discovery
(the reply's source IP is used afterwards).

## Using the library

```c
hd_posix_t px; hd_transport_t t; hd_client_t c; hd_device_t dev;
static uint8_t tx[HD_MIN_TX_BUF], rx[HD_MIN_RX_BUF], work[4096];

hd_posix_udp_open(&px, &t, "255.255.255.255", HD_UDP_PORT, /*broadcast*/1, 0);
hd_client_init(&c, &t, tx, sizeof tx, rx, sizeof rx, /*msg id seed*/ 1);
if (hd_discover(&c, &dev, 1, 2000) == 1) {
    hd_client_select(&c, &dev);                    // GUID + peer IP
    hd_text_opts_t o; hd_text_opts_default(&o, 32, 16);
    hd_send_text(&c, &o, "Hello", work, sizeof work);
    hd_set_brightness(&c, 50);
}
```

Memory: `work` holds the whole program file: 233 B for 32x16 static text, ~4 B per text column for a scrolling
marquee. Other targets: implement the four callbacks of `hd_transport_t` (`send`, `recv`, `now_ms`, optional
`set_peer`, `sleep_ms`).

## Layouts and live values

```c
hd_segment_t seg[2]; char buf[24]; uint8_t work[3072]; hd_layout_t lay;
seg[0] = hd_seg_fixed(0, 0, 64, 8, "Title");
seg[1] = hd_seg_live(0, 8, 64, 8, "T={}C", buf, sizeof buf);
hd_layout_init(&lay, 64, 16, seg, 2, work, sizeof work);
hd_layout_set_float(&lay, &seg[1], 23.5);   // 1 changed, 0 same
hd_layout_push(&lay, &c);                   // uploads only if changed and >= 2 s since the last one
```

Details, the research on card-side update paths (there is none) and limits: `docs/LAYOUT.md`.

## Arabic, RTL and fonts

The card only shows pixels, so all text work happens in the library, in this order: UTF-8 decode
(malformed bytes become U+FFFD) -> Arabic shaping -> bidi reordering -> glyph drawing.

```c
#include "huidu/hd_render.h"
static uint8_t bits[64 * 16 / 8];
hd_canvas_t cv;
int w, h;
hd_canvas_init(&cv, bits, sizeof bits, 64, 16, 0);
hd_text_measure(&hd_font_unifont16, "Temp 25° الحرارة", HD_DIR_AUTO, &w, &h);
hd_text_draw(&cv, &hd_font_unifont16, "Temp 25° الحرارة", 64 - w, 0, HD_DIR_AUTO); // right-aligned

// or let hd_send_text pick: Arabic text on a 16 px area -> 16 px Unifont, 32 px -> Unifont x2
hd_text_opts_t o; hd_text_opts_default(&o, 64, 16);
hd_send_text(&c, &o, "أهلا وسهلا", work, sizeof work);   // o.font / o.font_size / o.dir / o.marks to override
```

Preview without a card: `build/hdrender [-f 7|8|12|16] [-d rtl] [-m] "سلام"` prints the bitmap as ASCII art.

- **Fonts** (`hd_font.h`): `hd_font_5x7` (ASCII), `hd_font_latin8` (Latin-1), `hd_font_arabic12` and
  `hd_font_unifont16` (Latin-1 + Arabic; 16 px fills a P10). Pick one directly, by size class
  (`hd_font_by_size(HD_FONT_12)`), or with `hd_font_fit(area_h, text, &scale)`, which takes the largest
  font x integer scale that fits and covers the text. Plain ASCII text keeps the old 5x7 look in
  `hd_text_build_file` unless a font is set. Make other sizes/subsets with `tools/gen_font.py`
  (`fonts/README.md`; sources and licences: Unifont and Noto under SIL OFL 1.1, Spleen BSD-2).
- **Shaping**: isolated/initial/medial/final forms from a joining-type table (Arabic Presentation
  Forms-B, plus Forms-A for Persian/Urdu پ چ ژ ڤ ک گ ں ھ ہ ی ے), mandatory lam-alef ligatures,
  tatweel, ZWJ/ZWNJ. Harakat are dropped by default (`HD_MARKS_DROP`) or drawn zero-width over the
  previous letter (`HD_MARKS_DRAW`). Static tables of under 1 KB; no HarfBuzz, which is far too big for
  an ESP32 and not needed for bitmap fonts with presentation forms. Not done: optional ligatures,
  mark stacking or positioning beyond "centred above/below", letters outside the tables (drawn isolated).
- **Bidi**: a *simplified* UAX #9 for one line: weak/neutral/implicit rules (W1-W7, N1-N2, I1-I2),
  trailing whitespace, reversal, marks after their base and mirrored brackets. Base direction is
  the first strong letter (`HD_DIR_AUTO`) or forced (`HD_DIR_LTR`/`HD_DIR_RTL`). Latin words and digits
  stay left-to-right inside Arabic. Not supported: explicit embeddings/isolates (LRE, RLI, ...,
  ignored), bracket-pair resolution (N0), several paragraphs. As in the full algorithm, an ET sign after
  an Arabic-context number becomes neutral ("الحرارة 25°" shows °25).
- **Limits**: text that needs shaping/bidi is processed in a stack buffer of `HD_TEXT_MAX_CHARS`
  (default 160) codepoints, about 6 B of stack each (`-DHD_TEXT_MAX_CHARS=n` to change); longer text
  returns `HD_ERR_BUF`. Plain LTR text is streamed and has no limit. All fonts together are about 30 KB
  of flash; only the fonts you reference are linked, except that `hd_font_fit`/`hd_text_build_file`
  (auto mode) pull in all four.

## ESP-IDF

The repo root is an IDF component (`idf_component_register` when `ESP_PLATFORM`). Either put
it in your project's `components/` (or `EXTRA_COMPONENT_DIRS`) and add `REQUIRES huidu-p10`, or use the
component manager. In code include `hd_port_esp.h` and call `hd_esp_udp_open(...)` instead of the POSIX
port. A complete project is in `examples/esp32/`. Builds with ESP-IDF v6.1 for esp32 (`cd examples/esp32 && idf.py set-target esp32 build`); not run on hardware.

## License

Not chosen yet.
