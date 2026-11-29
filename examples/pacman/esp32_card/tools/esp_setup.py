#!/usr/bin/env python3
"""Wi-Fi setup helper for the pacman_card ESP32 app.
usage: python3 tools/esp_setup.py [/dev/ttyUSB0] [--listen]
Opens the serial console (115200), starts the ESP's setup prompts ('wifi') and passes your answers
through. The password prompt uses getpass, so it is not echoed on your screen. Needs pyserial
(IDF python env has it, or `pip install pyserial`). Ctrl-C quits. --listen only shows the log."""
import getpass
import sys
import time

import serial


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    port = args[0] if args else "/dev/ttyUSB0"
    ser = serial.Serial(port, 115200, timeout=0.3)
    if "--listen" not in sys.argv:
        ser.write(b"wifi\r")
    tail = ""
    idle = 0
    try:
        while True:
            data = ser.read(512)
            if data:
                txt = data.decode("utf-8", "replace").replace("\r", "")
                sys.stdout.write(txt)
                sys.stdout.flush()
                tail = (tail + txt)[-200:]
                idle = 0
                continue
            idle += 1
            last = tail.split("\n")[-1]
            if idle >= 2 and last.rstrip().endswith((":", "]:")) and ("Password" in last or "Choose" in last):
                if "Password" in last:
                    ans = getpass.getpass("")
                else:
                    ans = input()
                ser.write(ans.encode() + b"\r")
                tail = ""
                idle = 0
            if "OK joined" in tail:
                print("\nWi-Fi saved. Done.")
                time.sleep(0.5)
                return
    except KeyboardInterrupt:
        pass


main()
