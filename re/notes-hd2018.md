# HD2018 v1.0.35 – Huidu card network protocol (static RE, IDA)

Second source for `docs/PROTOCOL.md`. Static analysis only (nothing was run).
Tags: **VERIFIED** = read directly from decompiled/disassembled code; **INFERRED** = deduced / not fully traced.
IDA DBs on max-l5: `~/re/hd2018/db/HD2018.i64` (exe, image base 0x400000, x86 MFC140), `HDCommunicate.i64` (DLL, base 0x10000000).
Decompiles: `~/re/hd2018/db/HD2018.c`, `HDCommunicate.c`. Scratch: `~/re/hd2018/ida2/`.

## 1. Where the protocol lives
- `HD2018.exe` builds/parses the frames (MFC, no CRC table, no XML on the wire). Framing fn: `sub_451410` @0x451410 (+ plain variant `sub_4510E0` @0x4510E0). VERIFIED
- `HDCommunicate.dll` is only a **transport** (IOCP: UDP, TCP, serial, HID, optional WinPcap sniff `"ip and udp"`). One export `HDGetProcAddresss` @0x10001040 returns a 9-slot vtable: [0]=init, [1]=exit(0x10001460), [2]=ctl(0x10001190), [3]=config setter(0x10001400), [4]=register callback(0x100011C0; HD2018 registers cbs 1..9 at 0x4A9470+, e.g. 0x4AA260 = frame RX), [5]=start(0x10001430), [6]=send to 16-byte peer id(0x100011E0), [7]=send to `"a.b.c.d:port"` string (0x100012C0, used with `"255.255.255.255"` for broadcast), [8]=close peer(0x10001160). VERIFIED
- Other binaries: `http-server.exe` (libevent, serves XR809 firmware, LedArt uses `http://<ip>:8080/xr809Firmware.img`), `CloseFirewallWhenUpdateXr809.exe`, `curl.exe`. HD2018.exe also embeds a tiny **DHCP server** on UDP/67 (`sub_401F40` @0x401F40: `bind(htons(0x43))`, reply built from 1472-byte buffer) used for the XR809 Wi-Fi bring-up – not part of the card protocol. VERIFIED

## 2. Transport / ports
| item | value | tag |
|---|---|---|
| card UDP port | **6101** (`0x17D5` passed to send routine `sub_10010360` from `sub_100012C0` @0x100012C0) | VERIFIED const, role INFERRED |
| LedArt | `new DatagramPacket(..., 6101)` in N3/y.java:125, N3/z.java:197, N3/A.java:72, N3/m.java:52 | AGREES |
| local port | ephemeral (`bind(...htons(0))`, DLL 0x10008xxx) | VERIFIED |
| broadcast | UDP datagram to `255.255.255.255` (HD2018 0x4D6340, 0x4D6770; LedArt N3/E.java:144) | VERIFIED |
| TCP | DLL also opens TCP sockets (`WSASocketW(2,1,…)` @DLL 0x1000xxxx; port taken from per-card config "ServerPort"/CardList) | INFERRED; LedArt uses UDP only |
| serial/HID/WiFi | serial (`CommSerialport`, up to 230400 / 1843200 baud “HighSpeedIndex”), USB-HID, ESP/XR809 Wi-Fi; same frames | INFERRED |
| Settings (Appconfig/ini) | `AutoScanTimeUDP`=12000 ms default (0x2EE0), `AutoScanTimeTCP`=12000, `AutoScanTimeRadio`=5000, `Broadcast`, `SingleCardMode` | VERIFIED (0x4A9470) |
| Max RX buffer | 0x2800 (10240) bytes; DHCP/aux buffers 1472 | VERIFIED |

## 3. Frame layout (HD2016-style “HT” request / “HR” reply) — all multi-byte fields **big-endian**
### Request, plain (`sub_4510E0` @0x4510E0) — VERIFIED
```
off  len  field
0    2    'H','T' = 48 54
2    1    00
3    1    0x1B  (version/flavour: plain)
4    2    total frame length = payload_len + 30   (BE)
6    1    command id (see §6)
7    16   card GUID/ID  (all 00 = “unknown/any” e.g. xmmword_5ADF90; all FF = broadcast xmmword_5D82C0)
23   4    sequence (global counter dword_6497CC, ++ per frame; LedArt uses random int)
27   N    payload
27+N 2    checksum: 16-bit sum (mod 65536) of ALL preceding bytes 0..27+N-1, BE
29+N 1    0xAA
```
### Request, “password / device-lock” variant (`sub_451410` @0x451410, chosen when `sub_451360` @0x451360 returns true for the cmd, and a card password/lock context is present) — VERIFIED structure, field meaning of extra blob INFERRED
Header byte3 = **0x1F**, length = payload_len + extra_len + 34; after seq: `u16 (31+payload_len)`, `u16 extra_len`, payload, extra blob, checksum(sum16 BE), `AA`.
Extra blob (built at 0x451410, ~17 bytes + 2 strings): `00 11 00 01 <flag> <u16 len><str> <u16 len><str> …` — strings are audit info: app name `"hd2018"`, PC name, user (formatted by `sub_449AD0` @0x449AD0 as `"%Y/%m/%d %H:%M:%S,<a>,<b>,<c>"`), and the card GUID rendered as `{GUID}`. LedArt `N3/h.java: k()/m()` builds the same structure (shorts 17,1, byte 0, len/0 pairs). No hashing of the password was seen in HD2018 on this path (INFERRED: lock check is done by the card from the audit/guid strings; LedArt additionally has a separate AES/“HD7” protocol, see §8).
Commands that use it (0x451360): 1,2,4,7,8,14,16,17,18,19,20,21,22,23,24,26,30,33,34,35,37,38,41,42,44,46,49,51,60. LedArt `h.u()` list ⊂ this (lacks 33–35,37,41,42,44,46,60; adds 36). VERIFIED / AGREES mostly.

### Reply “HR” (parser `sub_459900` @0x459900, validator `sub_453CB0` @0x453CB0) — VERIFIED
```
0   2   'H','R' = 48 52
2   16  card GUID
18  2   header length = 0x001C (28)  – validator requires ==28
20  1   status / result code (0 = OK)
21  1   extra/flag byte
22  2   data length D
24  4   sequence (echo; returned as *a6)
28  D   data
28+D 2  sum16 BE of bytes 0..28+D-1
30+D 1  0xAA
```
Total = D+31. Validator returns 1 = exact frame, 2 = valid frame with trailing bytes (more frames in buffer). Matches LedArt `N3/j.java:516` (`getShort(0)==0x4852`, `short@18==28`, `short@22==len-31`, sum compare, last byte AA). AGREES.
Resync: parser scans byte-by-byte for `H`+`D` or `H`+`R` (0x459900).

### Other short frame “HD” (reply/short format, validator second half of 0x453CB0) — INFERRED
`'H','D', b2(&0x7F)=cmd/type, [3..4]=BE16, [7..8]=BE16 payload length P, byte at 11+P = 0xAA, checksum = sum(bytes 0..8)+sum(payload from 11)+… ; total 11+P+..`. Seen for serial/legacy path. Not needed for UDP. LedArt's `HD` frame is a different (little-endian, AES-encrypted “HD7”) format.

## 4. Checksum — VERIFIED
**Not a CRC.** `sum16 = (Σ bytes) & 0xFFFF`, written big-endian, followed by 0xAA terminator (loop at 0x4510E0 tail / 0x451410 tail; `sub_453CB0` validation loop). No polynomial/init/table exists in HD2018.exe or HDCommunicate.dll (grep for 0xEDB88320/0x1021/0x8408/0xA001/0x04C11DB7 → no hits). Matches LedArt `N3/h.java: j()`.
Computed examples (Python, reproduced from the algorithm; **not captured from a device**):
- GET_PARAMETERS (0x1B), GUID=00*16, seq=1, payload `00 0A 00 00 00 00 00 00 00 10`:
  `48 54 00 1B 00 28 1B 00000000000000000000000000000000 00000001 000A00000000000000 10 | 01 15 | AA` → full hex `4854001b00281b0000000000000000000000000000000000000001000a00000000000000100115aa` (40 B; sum=0x0115).
- Same with GUID `00112233445566778899aabbccddeeff`, seq=0x12345678: `4854001b00281b00112233445566778899aabbccddeeff12345678000a00000000000000100a20aa` (sum=0x0A20).
- Reply sample (built, to test parser): `485200112233445566778899aabbccddeeff001c0000000200000001 0102 08b4 aa`.

## 5. Discovery
- Discovery/probe = UDP broadcast to 255.255.255.255:6101 (HD2018 `sub_4D6340` @0x4D6340: SET_IP-style frame, GUID 00*16, built by `sub_455B20` @0x455B20; `sub_4D6770` @0x4D6770: cmd 0x27 `sub_45A6A0` @0x45A6A0 with GUID FF*16, payload `08 00 00 00 | 00 00 00 04 | 00 00 00 01`+…). VERIFIED that these are broadcast; their exact “find” semantics INFERRED.
- Replies are matched by GUID in `HR` header bytes 2..17 (callback `sub_4AA260` case 2 → `sub_459900`). The card GUID is how HD2018 addresses a specific card thereafter (unicast to its IP:6101). VERIFIED
- LedArt: discovery = `GET_PARAMETERS(27)` with payload `{0,10,0,0,0,0,0,0,0,16}` broadcast (N3/E.java:81-83 `B()`), GUID from card id string. HD2018 builds the same cmd 0x1B at `sub_459E10` @0x459E10: payload = `00 <len>` + 8 bytes (len field `v10[1]=v8`). **AGREES** (HD2018 payload bytes come from caller struct; LedArt constant is `00 0A 00 00 00 00 00 00 00 10`).
- GUID string → 16 bytes (LedArt `N3/l.java:59 d()`): 32 hex chars; first 4+2+2 bytes little-endian (Windows GUID layout), last 8 bytes as-is. HD2018 holds the raw 16 bytes (`IIDFromString` in 0x451410).

## 6. Command IDs (cmd byte @ offset 6) — HD2018 builder address → name (names from LedArt `N3/EnumC1076b`)
| id | name (LedArt) | HD2018 builder | payload notes |
|---|---|---|---|
|1| SET_HARDWARE_PARAMETER | via 0x451360 list only | |
|2| FILE_START | 0x452E90 | `05 | fileId(u16) | pktCount(u16)` |
|3| FILE_DATA | 0x453040 | `05 | fileId(u16) | pktIdx(u16) | ≤1000 B data` |
|4| FILE_END | 0x453200 | `03 | fileId(u16)` |
|7| SET_GUID | 0x454310 | |
|8| SET_CARD_NAME | 0x454980 | |
|14| SET_TIME_SWITCH | 0x455370 | |
|15| SCREEN_TEST | 0x455560 | |
|16| SET_IP_ADDRESS | 0x455B20 | 26-byte payload: [0]=u8, 4×IPv4-ish fields byte-reversed (ip/mask/gw/dns?) + 6 hex-pairs (MAC?) + flag |
|18| CLEAR_DATA | 0x454480 | `00 00`-ish 2 B |
|19| SET_SCREEN_PARAMETER | 0x454B00 | |
|20| SET_TIME | 0x454C40 | 22 B |
|21| SET_LUMINANCE | 0x4550F0 | |
|22| REBOOT | 0x4545F0 | 2 B |
|24/25/26| INIT/SEND/END_SEND_REAL_FILE | 0x453390 / 0x453740 / 0x453900 | realtime area |
|27| GET_PARAMETERS | 0x459E10 | `00 len …` |
|29/30/31| SEND_SMART_SETTING/HEAD/DATA | 0x4556E0 / 0x455880 | smart-settings (screen param file), chunk 1000 B |
|33,41| (unnamed in LedArt) | 0x51AC70 | |
|34| | 0x456090 | |
|35| | 0x453A90 | |
|36| COUNTING_TIMING | 0x454760 | |
|37| | 0x455ED0 | |
|38| SET_PLAY_MODE | 0x454F20 | |
|39| SET_SPECIFIED_PARAM | 0x45A6A0 | `08 …` |
|42| SET_YUN_SERVER | 0x45A070 | |
|44| HTTP_DOWNLOAD_FILE | 0x45ECB0 | |
|46,50| | 0x45DC60 / 0x45E030 | |
|48| READ_BACK_PROGRAM | – | not found as direct builder |
|49| SET_DEVICE_LOCK | 0x45DE10 | |
|59| READ_WRITE_FLASH | 0x45E390 / 0x45E590 / 0x45E790 | flash/firmware read-write |
|60,61| | 0x45EF50 / 0x45F230 | |
IDs 1–44 etc. **AGREE 1:1 with LedArt** where both exist. VERIFIED (cmd constant at builder), names INFERRED from LedArt.
There is **no XML on the wire**; the XML files (`CardList.xml`, `Appconfig.xml`, `FirmwareUpdate.xml`) are local metadata only (card capability table: id, pixel, widest/highest, Buffer size, communications bitmask).

## 7. Upload / program flow
Builder `sub_452B50` @0x452B50 (VERIFIED): `FILE_START(fileId = GetTickCount low16, pktCount = ceil(len/1000))` → N × `FILE_DATA(fileId, idx, 1000-byte slices)` → `FILE_END(fileId)`; frames are queued (`sub_45F6F0`) and sent through DLL slot 6/7; each reply (`HR`, status byte@20) is consumed by `sub_4AA260`/`0x4AB940`→`0x4B2E80`. Chunk = **1000 B**; matches LedArt `N3/C1078d` (5-byte file header, `1000`) and N3/z.java:121. Retry/timeout policy in LedArt: socket timeouts 3000/3300/3600/3900/4200 ms (N3/A.java:24). HD2018 retry timers not traced (INFERRED similar). Program file content is the `.hds`/`progam.hds`/`screen.hds` exported by the app (not analysed here). Typical order (INFERRED from strings/LedArt): GET_PARAMETERS → (SET_SCREEN_PARAMETER / SEND_SMART_*) → FILE_START/DATA/END (program) → CHANGE_PROGRAM_INDEX / SET_PLAY_MODE.

## 8. Agreements / disagreements with LedArt
- AGREE: port 6101/UDP; `HT 00 1B` frame; length = payload+30; GUID at 7; seq at 23; sum16 BE + 0xAA; 0x1F lock variant; `HR` reply layout (hdr 28, datalen@22, AA); cmd IDs; 1000-byte file chunk; file header `05 id cnt`.
- DIFFER: sequence = incrementing counter in HD2018 vs `Random.nextInt()` in LedArt (card does not seem to care → INFERRED). HD2018 has serial/HID/TCP transports + short `HD` frames; LedArt has **HD7 AES protocol** (`'H','D'`, LE, length+40, session key = MD5(pw+"64ACFEB8B6FE4EF082DB8F3CD428EB20") – N3/h.java:308) not present in HD2018.
- Newer cards (`SupportHD7`) require login (cmd 0) in LedArt; the P10 32x16 simple-colour cards in HD2018 use the plain `HT` path.

## 9. Firmware / upgrade images (for hw-firmware agent)
All on max-l5 under `~/re/hd2018/x/firmware/` (199 files; manifest `FirmwareUpdate.xml` maps card id/name → versions, header of each .bin starts with ASCII `HDV4.xx` + build date, then a 0x58-byte header; ARM-ish payload):
- `HD_E6x_*.bin` (E61–E66, 99–530 KB), `HD_S6x_*`, `HD_U6x_*`, `HD_W*`… ; e.g. `~/re/hd2018/x/firmware/HD_E62_1-15.bin` (sha256 2add6284…f8af, `HDV4.15 2018/04/13`).
- `~/re/hd2018/x/firmware/U6A.cod`, `~/re/hd2018/x/firmware/FirmwareUpdate.xml`
- FPGA bitstreams `~/re/hd2018/x/FPGAFile/FPGA-NN-MM.hds`
- XR809 Wi-Fi module image `~/re/hd2018/x/Wi_Fi(V0.31.03).bin` (starts `ea 04 00 01`, 249 828 B)
- Card DB: `~/re/hd2018/x/CardList.xml`; app cfg `Appconfig.xml`.

## 10. Open items (not resolved)
- Exact payload layouts for most SET_* commands (only decompiled byte stores present at the builder addresses above; use LedArt `N3/x.java` for field meanings).
- TCP port/behaviour and serial framing of HD2018 (DLL slots 2/3 config types 16–18).
- Whether card ignores seq mismatches; whether status codes follow LedArt `ResultMsg`.
