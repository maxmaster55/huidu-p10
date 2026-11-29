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
