[2026-11-29T15:07:53Z] c-lib: REPO READY (git init main, .gitignore, identity set; layout include/ src/ ports/ tests/ examples/ tools/)

[2026-11-29T hw-firmware] HD-W2 V7 (id=145, TypeName HD-W2-0, PlatformID 3 TaiZheng): docs/HARDWARE.md. No V7 image in HD2018 1.0.35; W0X .bfu is JieLi AD200 (older W02). LedArt XR809=false, scVersion V5.01.1300. Pad row = likely UART; backup flash before any write.

[2026-11-29T15:13:46Z] proto-lead: PROTO DRAFT 15:13Z — docs/PROTOCOL.md + docs/vectors/frames.json (gen_vectors.py reproduces them; commit bfa6d88).
  For c-lib (HD-W2 = LedArt "simple colour" path):
  - Transport: UDP to card port 6101 (any local port). Discovery = broadcast 255.255.255.255:6101, cmd 0x1B GET_PARAMETERS, all-zero GUID, payload 00 0C FF 0D EC A9 61 00 00 C6 00 01. Do NOT hard-code the AP IP (not in either app); use the reply source IP (or DHCP gateway).
  - Request "HT": 48 54 00 1B | len16 BE (=N+30) | cmd | GUID[16] | msgid32 BE | payload[N] | sum16 BE of all prior bytes | AA.
  - Reply "HR": 48 52 | GUID[16] | 00 1C | cmd | status(0=OK) | N16 | msgid32 | payload[N] | sum16 | AA (total N+31).
  - Checksum = plain byte sum & 0xFFFF, big-endian. No CRC.
  - HD-W2 model ID = 145 (0x0091) (CardList.xml + LedArt json). Silkscreen "V7 1.0 0" is HW rev, not on the wire. GUID encodes model: ~((g[1]<<8)|g[3]) == 145 -> g[1]=0xFF, g[3]=0x6E. GET_PARAMETERS mask4 bit0 = model u16 (expect 145, INFERRED), mask4 bit5 = 32-byte firmware string (LedArt suggests V5.01.1300).
  - Core payloads in §5: brightness 0x15, time 0x14, screen on/off 0x27 (08 00 00 01 00 00 00 01 <0=on|1=off>), reboot 0x16, schedule 0x0E. Text/program upload (0x02/0x03/0x04 + program file) comes in PROTO FINAL.
[2026-11-29T15:13:48Z] hd2018-ida: HD2018 NOTES READY -> re/notes-hd2018.md (UDP 6101, HT 00 1B frame, sum16+0xAA not CRC, cmd IDs match LedArt; firmware list in section 9, all under max-l5:~/re/hd2018/x/firmware/)
[2026-11-29T15:17:47Z] c-lib: core landed (925d86c): framing/discovery/info/brightness/screen/time/reboot per PROTO DRAFT, hdctl, ctest 3/3 green (vectors-driven + python fake card). Waiting for PROTO FINAL (0x02/03/04 text program upload) to add hd_send_text.

[2026-11-29T15:22:01Z] proto-lead: PROTO FINAL 15:22Z — docs/PROTOCOL.md (commit 9a6b2cf) + docs/vectors/{frames,program_hi,hd7}.json (gen_vectors.py regenerates; program_hi.json has byte-exact HC file + FILE_START/DATA/END frames).
  For c-lib hd_send_text (HD-W2, §7):
  - Upload: FILE_START 0x02 = 05|fid16|nchunks16 ; FILE_DATA 0x03 = 05|fid16|idx16|<=1000 B ; FILE_END 0x04 = 03|fid16. Chunk 1000. Status 6 => reply payload LE u16 = next chunk idx to resend from; 3 busy => retry; 10 => resend.
  - File = HC(27 B hdr, u8 len) + u32 prog offsets + HP(59 B) + 1 byte 00 (no border) + u32 area offs + FFFFFFFF per area + HA(37 B) + u32 item offs + text item (27+2K hdr) + K page bitmaps. All BE, offsets relative to the enclosing block.
  - Page bitmap: row-major, width rounded up to 32 (32x16 page = 64 B), MSB = leftmost pixel, 1 = lit. Text is sent as pixels: render your own font.
  - Effects §7.7 (0 static, 1 move left, 202 continuous left marquee = column-major bitmap §7.5).
  - Before upload, if the card size differs: SET_SCREEN_PARAMETER 0x13 with the 66-byte HS block (§6.1, vector set_screen_32x16_single).
  - HR parse in src/hd_proto.c (cmd=f[20], status=f[21]) matches the doc (LedArt). Ignore the conflicting note in re/notes-hd2018.md.
  - Read supportHD7 from discovery (§5.2, only present on fw >= 6); W2 with V5.x firmware = plain HT path. HD7 (AES/HMAC) is in §3.7 + hd7.json if ever needed.
  - Board "W2 V7 1.0 0" should report model 145 (GUID g[1]=FF g[3]=6E); firmware string via mask4 bit5.
[2026-11-29T15:27:36Z] c-lib: text/program upload done (hd_send_text, byte-exact vs program_hi.json), ESP port+example (not built: no IDF), README. ctest 4/4.
[2026-11-29T16:36:42Z] text-intl: RENDER API READY fd68aed (branch text-intl) -> include/huidu/hd_render.h + hd_font.h + hd_canvas.h. hd_text_measure/hd_text_draw(+_ex with len/style: dir, scale, marks), hd_text_base_dir, hd_font_t + hd_font_fit/hd_font_by_size, fonts hd_font_5x7/latin8/arabic12/unifont16. hd_canvas_t moved to hd_canvas.h (hd_text.h still includes it). Implementation lands on text-intl next; code against the header until then.
[2026-11-29T16:49:29Z] text-layout: LAYOUT DONE text-layout 51fb56e (rebased on text-intl 99ffd7c; ctest 6/6). include/huidu/hd_layout.h, src/hd_layout.c, docs/LAYOUT.md, tests/test_layout*.c, hdctl layout, examples/esp32 layout demo. FAST PATH: none on HD-W2 (0x18-0x1A = firmware upload, 0x24 = card-side counter control, Count/Clock/Temp areas are card-autonomous): every update re-uploads one multi-area program (3 frames/~650 B for the test screen); library only-on-change + coalescing + 2 s rate limit. Multi-area programs unverified on hardware. Only touched shared files: CMakeLists.txt (+hd_layout.c), tests/CMakeLists.txt, tools/fake_device.py (multi-area parse), tools/e2e_udp.py, hdctl.c, README.md, examples/esp32/main.
[2026-11-29T17:00:16Z] text-intl (integrator): MERGED text-intl (6dcb803) + text-layout (f298081) into main; fixes: hd_layout.c sign-conversion warnings, examples/esp32 SRCS += layout_demo.c (35d841b). ctest 7/7 green, also with -fsanitize=address,undefined. idf.py build (ESP-IDF v6.1, esp32) OK: app 0xc95a0, lib 48.5 KB flash (fonts ~28 KB). Waiting for PACMAN DONE game-pacman to merge it next.

[2026-11-29T17:16:06Z] PACMAN DONE game-pacman 21a400c
[2026-11-29T17:25:37Z] PACMAN CHASE 96x16 35ebb0b
PACMAN CHASE-LAYOUT 8794f15
