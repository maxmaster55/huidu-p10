# Huidu single-colour controller network protocol (HD-W2 focus)

Status: **DRAFT** — frame layout, discovery, checksum and core commands are byte-exact
from code; program/text upload section is being completed.

Sources (static analysis only, nothing executed):

- **LedArt** = Android app `cn.huidu.huiduapp` 3.18.18.1, jadx output (obfuscated
  packages `N3`, `G3`, `Y0`, `p148y3`, `com.huidu.applibs`). Single-colour path =
  `N3/A.java` (UDP transport), `N3/h.java` (frame builder), `N3/j.java` (reply
  parser), `N3/n.java` (commands), `N3/x.java` (payload helpers), `G3/c.java`
  (discovery), `p148y3/c.java` (query selectors).
- **HD2018** = Windows `HD2018.exe` 1.0.35 + `HDCommunicate.dll` (IDA 9.5).
  Frame builder `sub_4510E0`, auth-frame builder `sub_451410`, command
  builders listed in §6, reply dispatcher `sub_4ACDD0`.

Tags: **VERIFIED** = read directly from code in the named source(s) (byte layout,
constants). **INFERRED** = deduced from naming / usage / partial code; needs a
capture from a real card. "both" = LedArt and HD2018 agree.
**No packet has been checked against real hardware yet.**

## 0. Target card: Huidu HD-W2

| Item | Value | Tag / source |
|---|---|---|
| Model ID | **145 (0x0091)** | VERIFIED both: HD2018 `CardList.xml` `<Item id="145" ... TypeName="HD-W2-0">HD-W2</Item>`; LedArt `assets/simple_color_models.json` `{"id":145,"name":"W2"}` |
| Max load | 16384 px, max 1024 x 32 (LedArt `Swidth/Sheight` 1024x32), 20 regions (areas) | VERIFIED both (CardList.xml / json) |
| Colour | `Color_Model` 3, `MaxGray` 1 (single/dual colour, no grey levels) | VERIFIED LedArt json |
| Interfaces | Wi-Fi only (`communication:["WIFI"]`), HUB12 x2 + HUB08 x1 | VERIFIED LedArt json |
| Family | LedArt "simple colour" (`CardType.SIMPLE_COLOR`) path, NOT the full-colour (9527/TCP 6101 SDK) path | VERIFIED LedArt |
| Firmware hint | json `scVersion` "V5.01.1300" (version LedArt recommends) | VERIFIED LedArt json |

Board silkscreen "W2 V7 1.0 0" is the hardware revision; the protocol carries
the **model ID 145**, not "V7". The card's 16-byte GUID encodes the model
(§3.3): an HD-W2 GUID has `~((g[1]<<8)|g[3]) == 145`, i.e. **g[1]=0xFF,
g[3]=0x6E**. The firmware version string is returned by GET_PARAMETERS mask
byte b11 bit5 (32-byte ASCII, §5.2). INFERRED: that the W2 reports 145 in the
`model` field of GET_PARAMETERS (b11 bit0) — LedArt falls back to the GUID when
the field is absent.

## 1. Transports and ports

| Port | Use | Tag |
|---|---|---|
| **UDP 6101** (card side) | All single-colour commands + discovery. App sends from an ephemeral port, waits for one reply datagram (buffer 1024 B) from the card. | VERIFIED LedArt `N3/A.f()` (`new DatagramPacket(..., 6101)`), `G3/c.c()`; HD2018 `HDCommunicate` defaults `v1[668]=6101` |
| UDP 9527 broadcast | Full-colour card search (`G3/a`, payload `02 00 00 01 01 00`). **Not used by HD-W2.** | VERIFIED LedArt |
| TCP 6104 (HTTP) | Wi-Fi settings JSON: `GET http://<card>:6104` returns `{ap:{ssid,password}, ...}` (`WiFiSettingModel`); LedArt also POSTs to it. | VERIFIED LedArt `N3/r.java` (URL), JSON schema INFERRED |
| UDP 5101 / 6210 | Other defaults in HDCommunicate (`v1[667]=5101`, `+2300=6210`) — PC-side/other card families. | VERIFIED HD2018 constants, purpose INFERRED |

Timeouts/retries (LedArt `N3/A`): receive timeout per try 3000, 3300, 3600,
3900, 4200 ms (5 tries, same frame resent). On reply status
CHECKSUM_ERROR (10) the app sleeps 100 ms and resends. VERIFIED LedArt.

### Wi-Fi AP mode

The HD-W2 has no Ethernet; in AP mode the phone joins the card's own Wi-Fi.
Neither LedArt nor HD2018 hard-codes the AP IP: both find the card by
**broadcast discovery on UDP 6101** (§2) and then talk to the source IP of the
reply. Recommended for the C lib: after joining the AP, broadcast discovery to
`255.255.255.255:6101` (or unicast to the DHCP gateway address, which is the
card). INFERRED: the gateway is the card. The default AP IP is **not known
from the code**; do not hard-code it. LedArt warns if the AP password is
"88888888" or "12345678" (`strings.xml pwd_error_equal`), which suggests
88888888 is the factory AP password — INFERRED.

## 2. Discovery

Request (VERIFIED LedArt `G3/c.a()`): a normal `HT` frame (§3) with command
`GET_PARAMETERS` (0x1B), **all-zero GUID**, random message id, payload
`00 0C FF 0D EC A9 61 00 00 C6 00 01` (`p148y3.c.f32953f`), sent as a UDP
broadcast to `255.255.255.255:6101`.

Vector (`docs/vectors/frames.json` "discover", msg id 0x12345678):

```
48 54 00 1b 00 2a 1b 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 12 34 56 78
00 0c ff 0d ec a9 61 00 00 c6 00 01 05 e5 aa
```

Each card answers with an `HR` reply (§3.2) of command 0x1B, status 0. The
reply's GUID (bytes 2..17) is the card's identity — **store those 16 bytes and
put them in every later request**. The reply payload is a GET_PARAMETERS block
(§5.2) with width/height, colour/grey mode, net config, name, model, etc.
(LedArt `G3/c.f()` parses it). VERIFIED LedArt.

HD2018 uses the same command 0x1B for its search (`sub_459E10` builds a
`[len16][8 bytes]` 0x1B payload; dispatcher `sub_4ACDD0` case 0x1B validates the
GUID with the same nibble check as §3.3). VERIFIED HD2018, exact HD2018 mask
bytes INFERRED.

## 3. Framing

All multi-byte integers are **big-endian** unless stated. VERIFIED both.

### 3.1 Request frame `HT` (plain, no password) — VERIFIED both

LedArt `N3/h.j()`; HD2018 `sub_4510E0` is identical (HD2018 uses an
incrementing global counter `dword_6497CC` for the message id, LedArt uses
`Random().nextInt()`).

| Off | Len | Field |
|---|---|---|
| 0 | 2 | `48 54` "HT" |
| 2 | 2 | `00 1B` header length = 27 |
| 4 | 2 | total frame length = payload_len + 30 |
| 6 | 1 | command (§4) |
| 7 | 16 | card GUID (raw bytes from discovery reply; zeros for broadcast discovery) |
| 23 | 4 | message id (any value; echoed in the reply) |
| 27 | N | payload |
| 27+N | 2 | checksum = (sum of bytes 0 .. 26+N) & 0xFFFF |
| 29+N | 1 | `AA` |

### 3.2 Reply frame `HR` — VERIFIED LedArt (`N3/j.k()/n()`), HD2018 parser `sub_451C40` checks "HT"/"HR" + 0xAA

| Off | Len | Field |
|---|---|---|
| 0 | 2 | `48 52` "HR" |
| 2 | 16 | card GUID |
| 18 | 2 | `00 1C` (= 28, header length; LedArt rejects anything else) |
| 20 | 1 | command (echo) |
| 21 | 1 | status (§3.5) |
| 22 | 2 | payload length N (LedArt requires total = N + 31) |
| 24 | 4 | message id (echo of request) |
| 28 | N | payload |
| 28+N | 2 | checksum = sum of bytes 0 .. 27+N, & 0xFFFF |
| 30+N | 1 | `AA` |

Receivers should scan for "HR" (LedArt does) and validate length, trailer and
checksum.

### 3.3 Checksum — VERIFIED both

Plain 16-bit additive sum of every byte from the first `H` up to (not
including) the checksum field, truncated to 16 bits, stored big-endian. No CRC,
no init value, no XOR.

Worked example — "reboot" request, payload `02 01`:

```
48 54 00 1b 00 20 16 | 10 ff 12 6e 14 15 16 7a 58 19 01 1b 1c 1d 00 01 | 12 34 56 78 | 02 01 | 05 13 | aa
```
0x48+0x54+0x00+0x1B+0x00+0x20+0x16 = 0x0ED; GUID bytes sum = 0x30F;
msg id 0x12+0x34+0x56+0x78 = 0x114; payload 0x02+0x01 = 0x003;
total 0x0ED+0x30F+0x114+0x003 = **0x0513** → `05 13`, then `AA`.

### 3.4 Card GUID / card-id string — VERIFIED LedArt (`N3/l.java`)

On the wire it is 16 raw bytes. LedArt shows it as a 32-hex string built as
`%08x` of LE u32(bytes 0-3), `%04x` LE u16(4-5), `%04x` LE u16(6-7), then
`%08x` BE u32(8-11), `%08x` BE u32(12-15) (Windows GUID text order). A C lib
only needs the raw 16 bytes.

Model check (`l.b()`, `G3/c.d()`; HD2018 `sub_4ACDD0` case 0x1B uses the same
`^0xFD`/`& 0xE0` test):
```
w = g[6] | g[7]<<8;  k = ((w>>12)&15) ^ 13
valid = (((w>>8)&15) ^ k) == 0  &&  ((((~k)<<4) & 0xE0) ^ (g[8] & 0xE0)) == 0
model = (uint16_t)~((g[1]<<8) | g[3])          /* HD-W2: 145 */
```

### 3.5 Reply status codes — VERIFIED LedArt (`ReplyState`)

0 SUCCESS, 1 MISSING_HARDWARE_PARAMETER, 2 UNSUPPORTED_COMMAND, 3 SYSTEM_BUSY,
4 HEADER_LENGTH_ERROR, 5 IDENTIFIER_ERROR (wrong GUID), 6 SERIAL_NUMBER_ERROR,
7 MISSING_SCREEN_PARAMETER, 8 INVALID_MESSAGE, 9 SCREEN_SIZE_FAIL,
10 CHECKSUM_ERROR, 11 PASSWORD_EXPIRATION, 12 NO_RETURN, 13 FILE_SIZE_FAIL,
14 MODULE_TYPE_FAIL, 15 GET_PROGRAM_ADDR_FAIL, 16 DELETE_PROGRAM_SIG_FAIL,
17 PROGRAM_TYPE_FAIL, 18 PROGRAM_COUNT_FAIL, 19 PROGRAM_NONE_FAIL,
20 PROGRAM_ADDR_ERROR, 21 WEBINFO_ERROR, 22 MUSIC_TIME_SUCCESS,
23 BOOT_NOT_SUPPORT_WEB_UPDATE, 24 NO_DEVICE_KEY, 25 DEVICE_KEY_ERROR,
26 MISSING_LOG, 27 PASSWORD_SIMPLE, 28 HOST_COMPUTER_LOW, 29 MACHINE_CODE_ERROR,
30 MACHINE_CODE_TOO_SHORT, 31 DEVICE_KEY_TOO_SHORT, 32 UPGRADING_FIRMWARE,
33 UPGRADE_FIRMWARE_FINISH, 34 FLASH_ADDRESS_OVERLOAD, 35 FLASH_OPERATE_ERROR,
36 UPDATE_HARDWARE_FILE_ERROR, 37 PROGRAM_NOT_SUPPORT_READ_BACK,
38 FILE_VERIFICATION_FAILED; 0x80..0x86 = HD7 session errors.

### 3.6 Other frame variants (not needed for an unlocked HD-W2)

- **`HT` with password block** (header length 31, LedArt `h.k()`, HD2018
  `sub_451410`): used only when the card reports a device lock and the command
  is in the lock list. Layout: `"HT" 00 1F len16 cmd GUID[16] msgid32
  u16(31+N) u16(M) payload[N] pwdblock[M] sum16 AA`. VERIFIED LedArt; details in
  FINAL.
- **`DH` "HD7" session protocol** (LedArt `h.l()`, AES session key + MD5
  signature, little-endian header): only for cards that report HD7 support.
  INFERRED not used by HD-W2 by default; documented later if needed.

## 4. Command codes — VERIFIED LedArt enum `N3.EnumC1076b`; HD2018 builders call the same numbers

| Code | Name (LedArt) | HD2018 builder | Notes |
|---|---|---|---|
| 0x00 | HD7_LOGIN | – | HD7 only |
| 0x01 | SET_HARDWARE_PARAMETER | – | |
| 0x02 | FILE_START | `sub_452E90` | program/file upload start (§7) |
| 0x03 | FILE_DATA | `sub_453040` | upload chunk |
| 0x04 | FILE_END | `sub_453200` | upload end |
| 0x05 | FIND_DEVICES | – | |
| 0x06 | GET_HARDWARE_PARAMETER | – | |
| 0x07 | SET_GUID | `sub_454310` | 16-byte payload |
| 0x08 | SET_CARD_NAME | `sub_454980` (0x48 B) | |
| 0x09 | GET_SCREEN_PARAMETER | – | |
| 0x0E | SET_TIME_SWITCH | `sub_455370` (8 B) | power schedule |
| 0x0F | SCREEN_TEST | `sub_455560` (2 B) | |
| 0x10 | SET_IP_ADDRESS | `sub_455B20` | |
| 0x11 | SET_LISTEN_PORT | – | |
| 0x12 | CLEAR_DATA | `sub_454480` (`02 00`) | delete programs |
| 0x13 | SET_SCREEN_PARAMETER | `sub_454B00` | 66-byte "HS" block |
| 0x14 | SET_TIME | `sub_454C40` (0x16 B) | |
| 0x15 | SET_LUMINANCE | `sub_4550F0` (0x0F B) | |
| 0x16 | REBOOT | `sub_4545F0` (2 B) | HD2018 callers also labelled Open/CloseScreen |
| 0x17 | CHANGE_PROGRAM_INDEX | – | |
| 0x18/0x19/0x1A | INIT/SEND/END_SEND_REAL_FILE | `sub_453390`/`453740`/`453900` | real-time area |
| 0x1B | GET_PARAMETERS | `sub_459E10` | query + discovery |
| 0x1D-0x1F | SEND_SMART_SETTING/HEAD/DATA | `sub_4556E0`, `sub_455880` | |
| 0x24 | COUNTING_TIMING | `sub_454760` | |
| 0x26 | SET_PLAY_MODE | `sub_454F20` (7 B) | buttons/play mode |
| 0x27 | SET_SPECIFIED_PARAM | `sub_45A6A0` | generic param write (screen on/off) |
| 0x2A | SET_YUN_SERVER | `sub_45A070` | cloud server |
| 0x2C | HTTP_DOWNLOAD_FILE | `sub_45ECB0` | |
| 0x30 | READ_BACK_PROGRAM | – | |
| 0x31 | SET_DEVICE_LOCK | `sub_45DE10` | password |
| 0x33 | BIND_DEVICE | – | |
| 0x3B | READ_WRITE_FLASH | `sub_45E390` etc. | |
| 0x40 | RESTORE_SETTINGS | – | |

## 5. Core command payloads

Every payload starts with its own small header-length field (1 byte or u16);
treat payloads as opaque byte strings built exactly as below.

### 5.1 SET_LUMINANCE 0x15 — VERIFIED LedArt `n.u()`+`x.b()`; HD2018 `sub_4550F0` also 15 bytes, byte0=15

| Off | Len | Field |
|---|---|---|
| 0 | 1 | `0F` (payload length) |
| 1 | 1 | mode: 0 = fixed (Default), 1 = Auto (sensor), 2 = by time period |
| 2 | 1 | enable bits for the 3 time slots: bit0 slot1, bit1 slot2, bit2 slot3 |
| 3 | 1 | raw level for fixed mode (mode 0) / slot1 level (mode 2) |
| 4 | 1 | slot2 raw level |
| 5 | 1 | slot3 raw level |
| 6 | 3 | slot1 start, seconds since midnight, u24 BE |
| 9 | 3 | slot2 start u24 |
| 12 | 3 | slot3 start u24 |

Raw level = `E.b(percent)/2`, range 0..49 (49 = 100 %):
`E.b(p) = p<=48 ? p : p<=51 ? 50 : p<=97 ? p-1 : 98`. Read-back:
`percent = E.a(raw*2)`, `E.a(v) = v<=48 ? v : v<=51 ? 51 : v<=97 ? v+1 : 100`.
LedArt clamps unused slot levels to 98/2 = 49.

Vector "set_brightness_50": `... 15 <GUID> <id> 0f 00 00 19 31 31 00 00 00 00 00 00 00 00 00 <sum> aa`.

### 5.2 GET_PARAMETERS 0x1B — VERIFIED LedArt (`x.c()` request, `j.d()` reply)

Request payload: `00 09 m1 m2 m3 m4 m5 m6 m7` (u16 header length 9 + 7 selector
mask bytes). Selector presets (`p148y3.c`):

| Use | m1..m7 |
|---|---|
| power schedule | `00 00 20 00 00 00 00` |
| brightness | `00 00 40 00 00 00 00` |
| play mode + buttons | `20 00 80 00 00 00 00` |
| screen/hardware | `FF 0F 00 00 F1 02 00` |
| network | `00 00 00 20 00 00 00` |
| cloud server | `FF 0F 00 00 F1 06 FF` |

Reply payload: `u16 hdr_len` + (hdr_len-2) mask bytes echoed, then data fields
starting at offset `hdr_len`, present only if their bit is set, in this order:

- m1: b0 width u16, b1 height u16, b2 colour mode u8, b3 grey mode u8, b4 screen
  type u8, b5 play mode u8, b6 OE polarity u8, b7 data polarity u8
- m2: b0 use-138 u8, b1 data mirror u8, b2 latch polarity u8, b3 refresh u8,
  b4 card time u32, b5 network 24 B (4 B ip-mode, ip LE 4, mask LE 4, gw LE 4,
  MAC 6, 2 pad), b6 temperature u32, b7 humidity u32
- m3: b0 baud0 u32, b1 card id 16 B ASCII, b2 card name 72 B, b3 cross-screen
  12 x u16, b4 TCP port u32 + UDP port u32, b5 power on u24 + off u24 + enable
  u8, b6 brightness 14 B (same as §5.1 bytes 1..14), b7 buttons 4 x u8
- m4: b0 **model u16**, b1 program count u16, b2 current program u16, b3 device
  status u8 (4 = no screen size set), b4 baud1 u32, b5 **firmware version 32 B
  ASCII NUL-padded**, b6 production date 4 B
- m5: b0 CLK u8, b1 CLK width u8, b2 cur width u16, b3 cur height u16, b4 line
  remove u8, b5 single width u16, b6 single height u16, b7 screen-setting file id u32
- then 16 skipped bytes, then (only if hdr_len==9) m6: b1 scan frequency u8,
  b2 cloud enable u32; m7: b0 user 50 B, b1 server 256 B, b2 service id 256 B,
  b3 product id 256 B, …

### 5.3 SET_TIME 0x14 — VERIFIED LedArt `n.D()`

`0E` + u32 local time + u8 dst_flag + u32 dst_start + u32 dst_end (14 B).
Local time = Unix seconds of the local wall clock (UTC epoch + timezone raw
offset, +3600 if DST active). DST fields 0 when unused. HD2018 `sub_454C40`
sends a different 22-byte layout (byte0 = 22) — INFERRED to be the full-colour
/ newer format; use the LedArt 14-byte form for HD-W2.

### 5.4 Screen on/off — SET_SPECIFIED_PARAM 0x27 — VERIFIED LedArt `n.t()`/`n.C()`

Payload `08 <group u8> <param u16> <len u32> <data>`; screen power is
group 0, param 1, data 1 byte: **0 = on, 1 = off**.
off: `08 00 00 01 00 00 00 01 01`; on: `08 00 00 01 00 00 00 01 00`.
(HD2018 labels its 0x16 calls OpenScreen/CloseScreen; INFERRED alternative.)

### 5.5 REBOOT 0x16 — VERIFIED LedArt `n.s()`

Payload `02 <type u8>`. type 254 is sent fire-and-forget (no reply). Meaning of
other type values INFERRED (HD2018 uses this command for open/close screen too).

### 5.6 Power schedule SET_TIME_SWITCH 0x0E — VERIFIED LedArt `n.E()`/`x.f()`

`08` + on-time u24 (s since midnight) + off-time u24 + enable u8.

## 6. Session flow (plain HT path)

1. Join the card's AP (or same LAN). Open a UDP socket (any local port).
2. Broadcast discovery (§2); collect `HR` replies; remember GUID + source IP.
3. For each command: send `HT` frame to `<ip>:6101`, wait ≤3 s for an `HR` with
   the same command and message id; status 0 = success. Retry up to 5 times.
4. No login/handshake on the plain path. VERIFIED LedArt (`A.b()` with
   `isSupportHD7()==false` sends the frame directly).

## 7. Text programs (in progress)

LedArt builds the single-colour program file in Java (`Y0/m.java`: "HC"/"HA"
blocks for screen/program/area, text rendered to 1-bpp bitmaps) and uploads it
with FILE_START 0x02 / FILE_DATA 0x03 / FILE_END 0x04 (`N3/C1078d`, `N3/y`). The
byte layout will be in PROTO FINAL.
