# huidu-p10

Portable **C99** library for controlling Huidu LED controller cards (target: **HD-W2** driving P10 panels,
single colour, over Wi-Fi/UDP 6101). Built for ESP32 / embedded controllers: no `malloc`, no OS calls in
the core, caller-supplied buffers, I/O through a small transport struct.

> **Status: hardware-untested.** The protocol was reverse-engineered statically from the Huidu LedArt app and
> HD2018 (see `docs/PROTOCOL.md`, with VERIFIED / INFERRED tags). No packet has been checked against a real
> card. Everything below is verified only against byte vectors (`docs/vectors/`) and a fake card.

## Features

| Feature | API | Status |
|---|---|---|
| Discovery (UDP broadcast, GET_PARAMETERS) | `hd_discover` | per spec; reply layout partly inferred |
| Device info (size, model, firmware, name) | `hd_get_info`, `hd_guid_model` | model-in-reply INFERRED |
| Send text to an area (static, or scrolling marquee) | `hd_send_text`, `hd_text_build_file`, `hd_upload_file` | file layout from LedArt; never run on a card |
| Multi-area screens: fixed / scrolling / live-value text, update only on change, rate limited | `hd_layout_*`, `hdctl layout` | see `docs/LAYOUT.md`; no card-side fast path exists, every update re-uploads the file |
| Brightness 0..100 % | `hd_set_brightness` | per spec |
| Screen on/off | `hd_screen_power` | per spec |
| Time sync | `hd_set_time` | per spec (LedArt 14-byte form) |
| Logical screen size | `hd_set_screen_size` | **unverified**; defaults for play mode/screen type inferred |
| Reboot | `hd_reboot` | **unverified**: meaning of `type` unknown |

Not implemented: HD7 session protocol (newer firmware), device lock/password, power schedule,
Chinese/UTF-8 text (built-in font is ASCII 5x7), colour (single colour only), `.hds` P10 scan setup.

## Layout

```
include/huidu/   hd_transport.h  hd_proto.h  hd_text.h  hd_client.h  hd_layout.h
src/             hd_proto.c (framing/payloads, pure)  hd_text.c + hd_font5x7.c (canvas, program file)
                 hd_client.c (session over hd_transport_t)  hd_layout.c (areas, live values, push)
ports/posix/     sockets port + hdctl CLI          ports/esp-idf/  lwIP port
tests/           unit tests (vector driven), fake card
tools/           fake_device.py (UDP fake card), e2e_udp.py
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

## ESP-IDF

The repo root is an IDF component (`idf_component_register` when `ESP_PLATFORM`). Either put
it in your project's `components/` (or `EXTRA_COMPONENT_DIRS`) and add `REQUIRES huidu-p10`, or use the
component manager. In code include `hd_port_esp.h` and call `hd_esp_udp_open(...)` instead of the POSIX
port. A complete project is in `examples/esp32/`. **Not compiled yet** (no IDF toolchain on the dev machine).

## License

Not chosen yet.
