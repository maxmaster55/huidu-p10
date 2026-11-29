#!/usr/bin/env python3
"""Generate docs/vectors/*.json for the Huidu single-colour (HD-W2) UDP protocol.

Every builder here is a line-by-line port of the LedArt 3.18.18.1 Java
(N3/h.java j(), N3/x.java, N3/n.java, G3/c.java, p148y3/c.java) and was
cross-checked against HD2018 1.0.35 sub_4510E0 (frame) where noted.
Random fields (Java Random().nextInt() message id) are fixed to known
values so the bytes are reproducible.
Usage: python3 -I gen_vectors.py OUTDIR
"""
import json, os, struct, sys

CMD = dict(HD7_LOGIN=0, SET_HARDWARE_PARAMETER=1, FILE_START=2, FILE_DATA=3, FILE_END=4,
           FIND_DEVICES=5, GET_HARDWARE_PARAMETER=6, SET_GUID=7, SET_CARD_NAME=8,
           GET_SCREEN_PARAMETER=9, SET_TIME_SWITCH=14, SCREEN_TEST=15, SET_IP_ADDRESS=16,
           SET_LISTEN_PORT=17, CLEAR_DATA=18, SET_SCREEN_PARAMETER=19, SET_TIME=20,
           SET_LUMINANCE=21, REBOOT=22, CHANGE_PROGRAM_INDEX=23, INIT_SEND_REAL_FILE=24,
           SEND_REAL_FILE=25, END_SEND_REAL_FILE=26, GET_PARAMETERS=27, SEND_SMART_SETTING=29,
           SEND_SMART_HEAD=30, SEND_SMART_DATA=31, COUNTING_TIMING=36, SET_PLAY_MODE=38,
           SET_SPECIFIED_PARAM=39, SET_YUN_SERVER=42, HTTP_DOWNLOAD_FILE=44,
           READ_BACK_PROGRAM=48, SET_DEVICE_LOCK=49, BIND_DEVICE=51, READ_WRITE_FLASH=59,
           RESTORE_SETTINGS=64)

def sum16(b):
    return sum(b) & 0xFFFF

def ht_frame(cmd, guid, msg_id, payload):
    """LedArt N3/h.j() == HD2018 sub_4510E0: plain 'HT' request frame."""
    assert len(guid) == 16
    total = len(payload) + 30
    hdr = b"HT\x00\x1b" + struct.pack(">HB", total, cmd) + guid + struct.pack(">I", msg_id & 0xFFFFFFFF)
    body = hdr + payload
    return body + struct.pack(">H", sum16(body)) + b"\xaa"

def hr_frame(cmd, guid, status, msg_id, payload):
    """Card reply as validated by LedArt N3/j.k()/n(): 'HR' frame."""
    body = b"HR" + guid + struct.pack(">HBBHI", 28, cmd, status, len(payload), msg_id & 0xFFFFFFFF) + payload
    return body + struct.pack(">H", sum16(body)) + b"\xaa"

def guid_from_id(s):
    """LedArt N3/l.d(): 32-hex card-id string -> 16 wire bytes (LE u32, LE u16, LE u16, BE u32, BE u32)."""
    if len(s) < 32:
        return bytes(16)
    return (struct.pack("<IHH", int(s[0:8], 16), int(s[8:12], 16), int(s[12:16], 16))
            + struct.pack(">II", int(s[16:24], 16), int(s[24:32], 16)))

def id_from_guid(b):
    """LedArt N3/l.c(): inverse of guid_from_id."""
    a, c, d = struct.unpack("<IHH", b[:8]); e, f = struct.unpack(">II", b[8:])
    return "%08x%04x%04x%08x%08x" % (a, c, d, e, f)

def model_from_guid(g):
    """LedArt G3/c.d() / l.b(): validate GUID and extract 16-bit model = ~((g[1]<<8)|g[3])."""
    w = g[6] | (g[7] << 8)
    k = ((w >> 12) & 15) ^ 13
    if ((w >> 8) & 15) ^ k or ((((~k) << 4) & 0xE0) ^ (g[8] & 0xE0)):
        return None
    return (~((g[1] << 8) | g[3])) & 0xFFFF

def make_guid(model, rnd16):
    """LedArt N3/l.a(): build a valid single-colour GUID for `model` from 16 random bytes."""
    b = bytearray(rnd16)
    w = b[6] | (b[7] << 8)
    i8 = ((w & 0x0F00) << 4) | (w & 0xFF) | ((((w >> 8) & 15) ^ 13) << 8)
    b[6] = i8 & 0xFF; b[7] = (i8 >> 8) & 0xFF
    b[8] = (b[8] & 0x1F) | ((~(i8 >> 4)) & 0xE0)
    s7 = (~model) & 0xFFFF
    b[1] = (s7 >> 8) & 0xFF; b[3] = s7 & 0xFF
    b[10] = 1; b[14] = 0; b[15] = 1
    return bytes(b)

def get_params_payload(mask7):
    """LedArt N3/x.c(): [0x00, len+2] + selector mask bytes."""
    return bytes([0, len(mask7) + 2]) + bytes(mask7)

def bright_percent_to_raw(p):
    """LedArt util.E.b(p) then /2 (N3/x.b)."""
    if p < 0: v = 0
    elif p <= 48: v = p
    elif p <= 51: v = 50
    elif p <= 97: v = p - 1
    else: v = 98
    return v // 2

def luminance_payload(mode, default_pct, en=(0, 0, 0), pct=(100, 100, 100), secs=(0, 0, 0)):
    """LedArt N3/n.u() + x.b(): 15 bytes."""
    b = bytearray([15, mode, en[0] | (en[1] << 1) | (en[2] << 2)])
    b.append(bright_percent_to_raw(default_pct if mode == 0 else pct[0]))
    b.append(bright_percent_to_raw(pct[1])); b.append(bright_percent_to_raw(pct[2]))
    for s in secs:
        b += s.to_bytes(3, "big")
    return bytes(b)

def set_time_payload(local_epoch_s, dst=False, dst_start=0, dst_end=0):
    """LedArt N3/n.D(): 14 bytes; time = UTC epoch + raw tz offset (local wall clock as seconds)."""
    return struct.pack(">BIBII", 14, local_epoch_s, 1 if dst else 0, dst_start, dst_end)

def specified_param_payload(group, param, data):
    """LedArt N3/n.C(): [8, group, param_be16, len_be32] + data."""
    return bytes([8, group]) + struct.pack(">HI", param, len(data)) + bytes(data)

def hx(b):
    return b.hex(" ")

# ---------------------------------------------------------------- program file
# Port of LedArt Y0/m.java (g() screen "HC", x() program "HP", m() area "HA",
# s()/z() text item) + Y0/r.a() bitmap packing + C2136u (big-endian writer).

def pack_rows_1bpp(rows, width_px):
    """Y0/r.a() for colorLevel 0 (single colour), grayLevel 1: row-major,
    width/8 bytes per row, MSB = leftmost pixel, 1 = lit (red >= 128).
    `rows` = list of strings, '#' = lit."""
    assert width_px % 8 == 0
    out = bytearray()
    for r in rows:
        r = r.ljust(width_px, ".")
        for bx in range(0, width_px, 8):
            v = 0
            for i in range(8):
                if r[bx + i] == "#":
                    v |= 0x80 >> i
            out.append(v)
    return bytes(out)

def text_item(pages, effect=0, speed=10, hold=3, play_count=1, clear_immediately=False, rect_right=0xFFFF, headtail=False):
    """Y0/m.s() effects header + z(): pages = list of packed page bitmaps."""
    n = len(pages)
    h = bytearray()
    h += struct.pack(">H", 0)            # [0] header-A length (patched to 22)
    h += bytes([0x30])                   # [2] item type 48
    h += struct.pack(">HH", n, play_count)  # [3] page count, [5] play count
    h += bytes([0, 1])                   # [7] 0, [8] 1
    h += struct.pack(">H", rect_right if headtail else 0xFFFF)  # [9]
    h += struct.pack(">I", 0)            # [11] total bitmap bytes (patched)
    h += struct.pack(">I", 0)            # [15] full header length (patched)
    h += bytes([0])                      # [19]
    h += struct.pack(">H", 0xFFFF)       # [20] rect.right (patched)
    struct.pack_into(">H", h, 0, len(h)) # = 22
    h += bytes([effect, 1 if clear_immediately else 201])
    h += struct.pack(">H", speed) + bytes([hold])
    h += bytes(2 * n)
    struct.pack_into(">I", h, 15, len(h))
    struct.pack_into(">H", h, 20, rect_right)
    struct.pack_into(">I", h, 11, sum(len(p) for p in pages))
    return bytes(h) + b"".join(pages)

def area_block(x, y, w, h, items):
    """Y0/m.m(): 'HA' header (37 B) + u32 item offset table + items (no bg/border)."""
    hd = bytearray(b"HA") + struct.pack(">HHHHHH", 0, x, y, w, h, len(items))
    hd += bytes([0]) + struct.pack(">H", 0) + bytes(20)   # [17] bg, [21] border, [25] ext-bg offsets = 0
    struct.pack_into(">H", hd, 2, len(hd))                # 37
    off = len(hd) + 4 * len(items)
    tbl = bytearray()
    for it in items:
        tbl += struct.pack(">I", off); off += len(it)
    return bytes(hd) + bytes(tbl) + b"".join(items)

def program_block(areas, uuid16, play_by_time=False, start_time=0, end_time=86399,
                  play_by_duration=False, duration=600, weekdays=0x7F,
                  play_by_date=False, start_date=0, end_date=0):
    """Y0/m.x(): 'HP' header (59 B) + border (1 x 00 when none) + offsets + 0xFFFFFFFF x n + areas."""
    hd = bytearray(b"HP") + struct.pack(">H", 0) + bytes([len(areas), 1 if play_by_time else 0])
    hd += start_time.to_bytes(3, "big") + end_time.to_bytes(3, "big")
    hd += bytes([1 if play_by_duration else 0]) + duration.to_bytes(3, "big")
    hd += bytes([weekdays, 1 if play_by_date else 0]) + struct.pack(">IIII", start_date, end_date, 0, 0)
    hd += uuid16 + bytes([0xFF]) + struct.pack(">II", 0, 0)
    struct.pack_into(">H", hd, 2, len(hd))                # 59
    border = b"\x00"
    off = len(hd) + len(border) + 8 * len(areas)
    tbl = bytearray()
    for a in areas:
        tbl += struct.pack(">I", off); off += len(a)
    tbl += b"\xff\xff\xff\xff" * len(areas)
    return bytes(hd) + border + bytes(tbl) + b"".join(areas)

def screen_file(programs, trailer=b""):
    """Y0/m.g(): 'HC' header (27 B, u8 length) + u32 program offsets + programs [+ zipped screen.json]."""
    hd = bytearray(b"HC") + bytes([0]) + struct.pack(">H", len(programs)) + b"\xff\xff\xff\xff"
    hd += struct.pack(">H", 3) + struct.pack(">IIII", 0, 0, len(trailer), 0)
    hd[2] = len(hd)                                       # 27
    off = len(hd) + 4 * len(programs)
    tbl = bytearray()
    for p in programs:
        tbl += struct.pack(">I", off); off += len(p)
    if trailer:
        struct.pack_into(">I", hd, 23, off)
    return bytes(hd) + bytes(tbl) + b"".join(programs) + trailer

def screen_param_block(width, height, color_mode=0, gray_mode=1, double_screen=False,
                       sw_on=0, sw_off=0, sw_enable=False, play_mode=0, screen_type=0,
                       bright=(0, 0, 49, 49, 49, 0, 0, 0)):
    """LedArt N3/x.g(): 66-byte 'HS' block for SET_SCREEN_PARAMETER (0x13)."""
    b = bytearray(66)
    b[0:4] = b"HS\x00\x42"
    struct.pack_into(">HH", b, 4, width, height)
    b[12:15] = sw_on.to_bytes(3, "big"); b[15:18] = sw_off.to_bytes(3, "big"); b[18] = 1 if sw_enable else 0
    mode, en, lv0, lv1, lv2, t0, t1, t2 = bright
    b[19:24] = bytes([mode, en, lv0, lv1, lv2])
    b[24:27] = t0.to_bytes(3, "big"); b[27:30] = t1.to_bytes(3, "big"); b[30:33] = t2.to_bytes(3, "big")
    b[33] = play_mode; b[34] = screen_type
    # x.d() fallback cross-screen layout (used when ScreenParams has no layout)
    for i, v in zip(range(36, 59, 2), [4, 0, 8, 8, 0, 8, 16, 8, 4, 16, 8, 8]):
        b[i] = v
    b[59] = color_mode; b[60] = gray_mode; b[64] = 1 if double_screen else 0
    return bytes(b)

def file_frames(guid, data, file_id, chunk=1000, msg_id=0x1000):
    """LedArt N3/C1078d / HD2018 sub_452B50: FILE_START, FILE_DATA*, FILE_END."""
    n = (len(data) + chunk - 1) // chunk
    out = [("FILE_START", ht_frame(CMD["FILE_START"], guid, msg_id, struct.pack(">BHH", 5, file_id, n)))]
    for i in range(n):
        out.append(("FILE_DATA[%d]" % i, ht_frame(CMD["FILE_DATA"], guid, msg_id + 1 + i,
                                                  struct.pack(">BHH", 5, file_id, i) + data[i * chunk:(i + 1) * chunk])))
    out.append(("FILE_END", ht_frame(CMD["FILE_END"], guid, msg_id + 1 + n, struct.pack(">BH", 3, file_id))))
    return out

def hd7_key(password):
    """LedArt N3/h.p(): MD5(password + salt) or MD5(32 zero bytes) when empty."""
    import hashlib
    data = (password + "64ACFEB8B6FE4EF082DB8F3CD428EB20").encode() if password else bytes(32)
    return hashlib.md5(data).digest()

def dh_frame(cmd, payload, key16, session_id8, counter, msg_id, login=False):
    """LedArt N3/h.l(): HD7 'HD' request (little-endian header, AES-128-ECB/PKCS7, HMAC-MD5)."""
    import hmac, hashlib
    from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes
    from cryptography.hazmat.primitives import padding
    enc = cmd not in (CMD["FILE_DATA"], CMD["SEND_REAL_FILE"])
    data = payload
    if enc:
        p = padding.PKCS7(128).padder(); pt = p.update(payload) + p.finalize()
        c = Cipher(algorithms.AES(key16), modes.ECB()).encryptor(); data = c.update(pt) + c.finalize()
    total = len(data) + 40
    buf = (b"HD" + struct.pack("<H", total) + bytes([0x17]) + session_id8
           + struct.pack("<I", 0 if login else counter) + bytes([0xC1 if enc else 0xC0])
           + struct.pack("<I", msg_id & 0xFFFFFFFF) + bytes([cmd]) + data)
    return buf + hmac.new(key16, buf, hashlib.md5).digest() + b"\xaa"

HI_32x16 = [
    "................................",
    "................................",
    "....##....##....######..........",
    "....##....##......##............",
    "....##....##......##............",
    "....##....##......##............",
    "....########......##............",
    "....########......##............",
    "....##....##......##............",
    "....##....##......##............",
    "....##....##......##............",
    "....##....##....######..........",
    "................................",
    "................................",
    "................................",
    "................................",
]

def main(out):
    os.makedirs(out, exist_ok=True)
    # Example HD-W2 GUID: model 145 (0x0091) applied to a fixed "random" 16 bytes.
    rnd = bytes(range(0x10, 0x20))
    guid = make_guid(145, rnd)
    assert model_from_guid(guid) == 145
    card_id = id_from_guid(guid)
    assert guid_from_id(card_id) == guid
    MSG = 0x12345678
    vecs = []

    def add(name, desc, derived, req, reply=None, extra=None):
        v = dict(name=name, description=desc, derived_from=derived,
                 transport="UDP", dst_port=6101, request_hex=hx(req), request_len=len(req))
        if reply is not None:
            v["reply_hex"] = hx(reply); v["reply_len"] = len(reply)
        if extra: v.update(extra)
        vecs.append(v)

    # 1. discovery (broadcast, all-zero GUID)
    disc_payload = bytes([0x00, 0x0C, 0xFF, 0x0D, 0xEC, 0xA9, 0x61, 0x00, 0x00, 0xC6, 0x00, 0x01])
    add("discover", "Single-colour card search: GET_PARAMETERS(0x1B) with all-zero GUID, broadcast to 255.255.255.255:6101",
        "LedArt G3/c.a(): h.j(GET_PARAMETERS, \"\", y3.c.f32953f) ; msg_id is Random().nextInt() in the app, fixed here",
        ht_frame(CMD["GET_PARAMETERS"], bytes(16), MSG, disc_payload),
        extra=dict(dst_ip="255.255.255.255", msg_id=MSG))
    # 2. get brightness
    add("get_brightness", "GET_PARAMETERS(0x1B) selecting only the brightness block (mask byte3 bit6)",
        "LedArt N3/n.c(): x.c(y3.c.f32949b={0,0,0x40,0,0,0,0})",
        ht_frame(CMD["GET_PARAMETERS"], guid, MSG, get_params_payload([0, 0, 0x40, 0, 0, 0, 0])),
        reply=hr_frame(CMD["GET_PARAMETERS"], guid, 0, MSG,
                       bytes([0, 9, 0, 0, 0x40, 0, 0, 0, 0]) + luminance_payload(0, 50)[1:]),
        extra=dict(reply_note="SYNTHETIC reply built from the LedArt parser N3/j.d(): header u16=9, 7 mask bytes echoed, then the 14-byte brightness block (mode 0, raw 25 = 50%)",
                   msg_id=MSG, card_id=card_id, guid_hex=hx(guid)))
    # 3. set brightness 50%, fixed mode
    add("set_brightness_50", "SET_LUMINANCE(0x15): fixed brightness 50 %",
        "LedArt N3/n.u() + N3/x.b(); E.b(50)=50 -> /2 = 25 (0x19)",
        ht_frame(CMD["SET_LUMINANCE"], guid, MSG, luminance_payload(0, 50)),
        reply=hr_frame(CMD["SET_LUMINANCE"], guid, 0, MSG, b""),
        extra=dict(reply_note="SYNTHETIC minimal success reply (status 0, empty payload) per N3/j.k(); real cards may append data",
                   msg_id=MSG))
    add("set_brightness_100", "SET_LUMINANCE(0x15): fixed brightness 100 % (raw 49)",
        "LedArt N3/n.u() + N3/x.b(); E.b(100)=98 -> /2 = 49",
        ht_frame(CMD["SET_LUMINANCE"], guid, MSG, luminance_payload(0, 100)), extra=dict(msg_id=MSG))
    # 4. set time 2026-11-29 12:00:00 local (UTC+0), no DST
    t = 1795953600  # 2026-11-29T12:00:00Z
    add("set_time", "SET_TIME(0x14): 2026-11-29 12:00:00 local wall clock, no DST",
        "LedArt N3/n.D(): [14][u32 local-epoch-seconds][dst flag][u32][u32]",
        ht_frame(CMD["SET_TIME"], guid, MSG, set_time_payload(t)), extra=dict(msg_id=MSG, local_epoch=t))
    # 5. screen off / on via SET_SPECIFIED_PARAM group 0 param 1
    add("screen_off", "SET_SPECIFIED_PARAM(0x27) group 0 param 1 = 1 -> screen OFF",
        "LedArt N3/n.t(card,false) -> C(card,0,1,{!false?1:0})",
        ht_frame(CMD["SET_SPECIFIED_PARAM"], guid, MSG, specified_param_payload(0, 1, [1])), extra=dict(msg_id=MSG))
    add("screen_on", "SET_SPECIFIED_PARAM(0x27) group 0 param 1 = 0 -> screen ON",
        "LedArt N3/n.t(card,true) -> C(card,0,1,{0})",
        ht_frame(CMD["SET_SPECIFIED_PARAM"], guid, MSG, specified_param_payload(0, 1, [0])), extra=dict(msg_id=MSG))
    # 6. reboot
    add("reboot", "REBOOT(0x16) payload [2, 1]",
        "LedArt N3/n.s(card, i6): payload {2, i6}; i6=254 = no-reply variant; i6=1 shown (value meaning INFERRED)",
        ht_frame(CMD["REBOOT"], guid, MSG, bytes([2, 1])), extra=dict(msg_id=MSG))

    # 7. schedule
    add("set_time_switch", "SET_TIME_SWITCH(0x0E): on 07:00:00, off 23:00:00, enabled",
        "LedArt N3/n.E() + x.f(): [8][u24 on][u24 off][enable]",
        ht_frame(CMD["SET_TIME_SWITCH"], guid, MSG, bytes([8]) + (7 * 3600).to_bytes(3, "big")
                 + (23 * 3600).to_bytes(3, "big") + b"\x01"), extra=dict(msg_id=MSG))
    # 8. screen parameters for one P10 (32x16, single colour)
    hs = screen_param_block(32, 16)
    add("set_screen_32x16_single", "SET_SCREEN_PARAMETER(0x13): 66-byte HS block, 32x16, colour 0 (single), grey 1",
        "LedArt N3/n.A() + N3/x.g(); brightness block fixed 100 %, cross-screen = x.d() fallback; play/screen type 0 (INFERRED defaults)",
        ht_frame(CMD["SET_SCREEN_PARAMETER"], guid, MSG, hs), extra=dict(msg_id=MSG, hs_block_hex=hx(hs)))

    # 9. program file: one screen, one program, one 32x16 area, one static text page "HI"
    page = pack_rows_1bpp(HI_32x16, 32)
    item = text_item([page], effect=0, speed=10, hold=3, rect_right=21)
    area = area_block(0, 0, 32, 16, [item])
    prog_uuid = bytes.fromhex("00112233445566778899aabbccddeeff")
    prog = program_block([area], prog_uuid)
    scr = screen_file([prog])
    frames = file_frames(guid, scr, 0xBEEF)
    prog_vec = dict(name="program_hi_32x16", derived_from="LedArt Y0/m.java g()/x()/m()/s()/z(), Y0/r.a(), N3/C1078d; "
                    "bitmap hand-drawn instead of Android font rendering; no zipped screen.json trailer (LedArt omits it for XR809 cards)",
                    page_bitmap_hex=hx(page), text_item_hex=hx(item), area_hex=hx(area), program_hex=hx(prog),
                    screen_file_hex=hx(scr), screen_file_len=len(scr),
                    upload=[dict(step=n, request_hex=hx(b)) for n, b in frames], file_id=0xBEEF, chunk=1000)

    # 10. HD7 ('HD') path — only for cards whose discovery reply reports supportHD7=1
    try:
        k0 = hd7_key("")
        login = dh_frame(CMD["HD7_LOGIN"], bytes([1, 2, 3, 4]) + b"hd", k0, bytes(8), 0, MSG, login=True)
        sess_id = bytes.fromhex("a1a2a3a4a5a6a7a8"); sess_key = bytes.fromhex("000102030405060708090a0b0c0d0e0f")
        lum = dh_frame(CMD["SET_LUMINANCE"], luminance_payload(0, 50), sess_key, sess_id, 1, MSG)
        hd7 = dict(name="hd7", derived_from="LedArt N3/h.l(), h.n(), h.p(); AES via python cryptography",
                   empty_password_key_hex=hx(k0),
                   login_request_hex=hx(login),
                   login_note="payload = 4-byte host id hash + host log string (\"hd\" placeholder, content INFERRED free-form)",
                   session_example=dict(session_id_hex=hx(sess_id), session_key_hex=hx(sess_key), counter=1,
                                        set_brightness_50_hex=hx(lum)))
        with open(os.path.join(out, "hd7.json"), "w") as f:
            json.dump(hd7, f, indent=2)
    except ImportError:
        print("cryptography missing: hd7.json not generated")

    with open(os.path.join(out, "frames.json"), "w") as f:
        json.dump(dict(generator="docs/vectors/gen_vectors.py", example_guid_hex=hx(guid),
                       example_card_id=card_id, example_model=145, vectors=vecs), f, indent=2)
    with open(os.path.join(out, "program_hi.json"), "w") as f:
        json.dump(prog_vec, f, indent=2)
    print("screen file", len(scr), hx(scr))
    for n, b in frames: print(n, hx(b))
    for v in vecs:
        print(v["name"], v["request_hex"])
        if "reply_hex" in v: print("  reply", v["reply_hex"])
    print("guid", hx(guid), card_id)

if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else "vectors")
