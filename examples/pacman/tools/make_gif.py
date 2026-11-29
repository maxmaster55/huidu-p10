#!/usr/bin/env python3
"""raw framebuffer stream (pacman_sim --demo) -> animated GIF with an LED-panel look.
usage: make_gif.py in.bin W H out.gif [--scale 12] [--fps 10]"""
import sys
from PIL import Image, ImageDraw

def main():
    a = sys.argv[1:]
    src, w, h, out = a[0], int(a[1]), int(a[2]), a[3]
    scale = int(a[a.index("--scale") + 1]) if "--scale" in a else 12
    fps = int(a[a.index("--fps") + 1]) if "--fps" in a else 10
    data = open(src, "rb").read()
    fb = w // 8 * h
    frames = []
    for n in range(len(data) // fb):
        f = data[n * fb:(n + 1) * fb]
        im = Image.new("RGB", (w * scale, h * scale), (12, 6, 4))
        d = ImageDraw.Draw(im)
        for y in range(h):
            for x in range(w):
                on = f[y * (w // 8) + x // 8] & (0x80 >> (x % 8))
                c = (255, 170, 20) if on else (45, 22, 14)
                m = scale // 8 + 1
                d.ellipse([x * scale + m, y * scale + m, (x + 1) * scale - m - 1, (y + 1) * scale - m - 1], fill=c)
        frames.append(im.convert("P", palette=Image.ADAPTIVE, colors=8))
    frames[0].save(out, save_all=True, append_images=frames[1:], duration=1000 // fps, loop=0, optimize=True)
    print(out, len(frames), "frames")

main()
