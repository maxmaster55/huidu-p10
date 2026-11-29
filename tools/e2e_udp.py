#!/usr/bin/env python3
"""End-to-end test: run hdctl (real UDP sockets) against tools/fake_device.py.
usage: e2e_udp.py /path/to/hdctl"""
import os
import socket
import subprocess
import sys
import threading

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fake_device as fd  # noqa: E402


def main():
    hdctl = sys.argv[1]
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.bind(("127.0.0.1", 0))
    port = sock.getsockname()[1]
    card = fd.Card()
    stop = threading.Event()
    th = threading.Thread(target=fd.serve, args=(sock, card, False, stop.is_set), daemon=True)
    th.start()
    fails = 0

    def run(*args):
        r = subprocess.run([hdctl, "-a", "127.0.0.1", "-p", str(port), *args],
                           capture_output=True, text=True, timeout=30)
        return r.returncode, r.stdout + r.stderr

    def check(name, cond, info=""):
        nonlocal fails
        print(("ok   " if cond else "FAIL ") + name + ("" if cond else f"  {info}"))
        fails += 0 if cond else 1

    rc, out = run("discover")
    check("discover", rc == 0 and "model=145" in out and "size=64x16" in out and "fw=V5.01.1300" in out, out)
    rc, out = run("info")
    check("info", rc == 0 and fd.GUID.hex() in out, out)
    rc, out = run("brightness", "50")
    check("brightness 50", rc == 0 and card.brightness_raw == 25, out)
    rc, out = run("brightness", "100")
    check("brightness 100", rc == 0 and card.brightness_raw == 49, out)
    rc, out = run("off")
    check("screen off", rc == 0 and card.screen_on is False, out)
    rc, out = run("on")
    check("screen on", rc == 0 and card.screen_on is True, out)
    rc, out = run("time")
    check("time sync", rc == 0 and card.local_time is not None and card.local_time > 1.7e9, out)
    rc, out = run("reboot", "1")
    check("reboot", rc == 0 and card.rebooted, out)
    rc, out = run("-s", "32x16", "text", "HI")
    p = card.program
    rows = fd.page_rows(p) if p else []
    # independent glyph data for 'H' and 'I' (5x7 font columns, bit0 = top), drawn at scale 2
    H, I = [0x7F, 0x08, 0x08, 0x08, 0x7F], [0x00, 0x41, 0x7F, 0x41, 0x00]
    def glyph_rows(cols, scale=2):
        return ["".join("#" if cols[c] & (1 << r) else "." for c in range(5) for _ in range(scale))
                for r in range(7) for _ in range(scale)]
    gh, gi = glyph_rows(H), glyph_rows(I)
    ok = bool(p) and p["effect"] == 0 and p["area"] == (0, 0, 32, 16) and len(rows) == 16
    if ok:
        # text 22 px wide centred in 32 px => starts at x=5; glyph rows start at y=1; pitch 12 px
        for r in range(14):
            if rows[1 + r][5:15] != gh[r] or rows[1 + r][17:27] != gi[r]:
                ok = False
    check("text 'HI' uploaded and pixel-exact", rc == 0 and ok, out + "\n" + "\n".join(rows))
    rc, out = run("text", "THE QUICK BROWN FOX")
    check("long text becomes marquee", rc == 0 and card.program and card.program["effect"] == 202, out)
    rc, out = run("layout", "fixed,center:Title", "scroll:a long message here", "live,d=1:T={}C=23.46")
    check("layout: rows too short for the font rejected", rc != 0 and "taller than area" in out, out)
    rc, out = run("layout", "fixed,center@0,0,64,8:Title", "live,d=1,right@32,8,32,8:T={}C=23.46", "scroll@0,8,32,8:a long message")
    p = card.program
    areas = p["areas"] if p else []
    ok = (rc == 0 and len(areas) == 3 and [a["area"] for a in areas] == [(0, 0, 64, 8), (32, 8, 32, 8), (0, 8, 32, 8)]
          and [a["effect"] for a in areas] == [0, 0, 202])
    check("layout: fixed + live + scroll uploaded as 3 areas", ok, out + repr([(a["area"], a["effect"]) for a in areas]))
    rc, out = run("layout", "fixed@0,0,64,8:A", "fixed@0,4,64,8:B")
    check("layout: overlap rejected before any upload", rc != 0 and "overlaps" in out, out)
    rc, out = run("layout", "bogus:x")
    check("layout: bad spec rejected", rc != 0, out)
    rc, out = run("-s", "64x16", "setsize")
    check("set screen size", rc == 0 and card.screen_size == (64, 16), out)
    rc, out = run("bogus")
    check("bad command rejected", rc != 0, out)

    stop.set()
    th.join(2)
    sys.exit(1 if fails else 0)


if __name__ == "__main__":
    main()
