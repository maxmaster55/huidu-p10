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

    # checksum worked example data
    v0 = vecs[0]
    with open(os.path.join(out, "frames.json"), "w") as f:
        json.dump(dict(generator="docs/vectors/gen_vectors.py", example_guid_hex=hx(guid),
                       example_card_id=card_id, example_model=145, vectors=vecs), f, indent=2)
    for v in vecs:
        print(v["name"], v["request_hex"])
        if "reply_hex" in v: print("  reply", v["reply_hex"])
    print("guid", hx(guid), card_id)

if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else "vectors")
