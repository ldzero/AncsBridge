"""Generate assets/AncsBridge.ico matching tray.cpp::make_app_icon().

Run: python assets/make_icon.py
Produces a multi-resolution ICO (16/24/32/48/64/128/256 px) for the EXE resource.
"""
import math
import os
from PIL import Image, ImageDraw

S = 1024


def bezier(p0, p1, p2, p3, steps=64):
    out = []
    for i in range(steps + 1):
        t = i / steps
        u = 1 - t
        x = u**3 * p0[0] + 3 * u * u * t * p1[0] + 3 * u * t * t * p2[0] + t**3 * p3[0]
        y = u**3 * p0[1] + 3 * u * u * t * p1[1] + 3 * u * t * t * p2[1] + t**3 * p3[1]
        out.append((x, y))
    return out


def main():
    inset = S * 0.05
    # Diagonal blue gradient: (88,152,255) -> (33,86,222), same as tray.cpp
    grad = Image.new("RGBA", (S, S))
    px = grad.load()
    for y in range(S):
        for x in range(S):
            t = (x + y) / (2 * (S - 1))
            px[x, y] = (
                round(88 + (33 - 88) * t),
                round(152 + (86 - 152) * t),
                round(255 + (222 - 255) * t),
                255,
            )

    im = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    mask = Image.new("L", (S, S), 0)
    ImageDraw.Draw(mask).rounded_rectangle(
        (inset, inset, S - inset, S - inset), radius=S * 0.24, fill=255
    )
    im.paste(grad, (0, 0), mask)
    d = ImageDraw.Draw(im)
    white = (255, 255, 255, 255)

    cx = S * 0.5
    lx, rx = cx - S * 0.23, cx + S * 0.23
    top_y, mid_y, bot_y = S * 0.22, S * 0.43, S * 0.60
    bell = bezier((lx, mid_y), (lx, top_y), (rx, top_y), (rx, mid_y))
    bell += [
        (rx, bot_y),
        (cx + S * 0.31, S * 0.655),
        (cx - S * 0.31, S * 0.655),
        (lx, bot_y),
    ]
    d.polygon(bell, fill=white)
    d.ellipse((cx - S * 0.055, S * 0.175, cx + S * 0.055, S * 0.265), fill=white)
    d.ellipse((cx - S * 0.085, S * 0.675, cx + S * 0.085, S * 0.780), fill=white)

    # Red notification badge with blue rim
    d.ellipse((S * 0.635, S * 0.130, S * 0.905, S * 0.400), fill=(47, 108, 240, 255))
    d.ellipse((S * 0.658, S * 0.153, S * 0.882, S * 0.377), fill=(255, 84, 84, 255))

    base = im.resize((256, 256), Image.Resampling.LANCZOS)
    out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "AncsBridge.ico")
    base.save(
        out,
        format="ICO",
        sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)],
    )
    print("wrote", out, os.path.getsize(out), "bytes")


if __name__ == "__main__":
    main()
