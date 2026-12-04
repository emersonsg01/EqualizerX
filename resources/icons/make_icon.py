"""Tesseract Equalizer app icon - Dusty Blue Suede palette.

A tesseract (cube inside a cube, corners joined) seen from the front, with an
equalizer inside the inner cube. Drawn at 4096 px and downsampled for clean
edges. Writes:
  tesseract_equalizer.png (1024), tesseract_equalizer_256.png, tesseract_equalizer.ico

    python make_icon.py
"""
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter

HERE = Path(__file__).parent
S = 4096

# Dusty Blue Suede (minha-paleta)
DEEP = (21, 29, 39)        # #151D27
SURFACE = (28, 39, 51)     # #1C2733
ELEVATED = (36, 50, 70)    # #243246
BORDER = (51, 68, 90)      # #33445A
SLATE = (66, 92, 122)      # #425C7A
ACCENT = (122, 150, 184)   # #7A96B8
PRIMARY_DARK = (157, 180, 209)  # #9DB4D1
MIST = (201, 214, 229)     # #C9D6E5
LIGHT = (238, 242, 246)    # #EEF2F6


def lerp(a, b, t):
    return tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(3))


def main():
    img = Image.new("RGBA", (S, S), (0, 0, 0, 0))

    # Rounded-square plate with a vertical gradient (#243246 -> #151D27)
    plate = Image.new("RGB", (S, S))
    pd = ImageDraw.Draw(plate)
    for y in range(S):
        t = y / (S - 1)
        pd.line((0, y, S, y), fill=lerp(ELEVATED, DEEP, t ** 0.9))
    mask = Image.new("L", (S, S), 0)
    margin = int(S * 0.035)
    radius = int(S * 0.225)
    ImageDraw.Draw(mask).rounded_rectangle((margin, margin, S - margin, S - margin), radius, fill=255)
    img.paste(plate, (0, 0), mask)
    d = ImageDraw.Draw(img)
    d.rounded_rectangle((margin, margin, S - margin, S - margin), radius, outline=BORDER + (255,), width=int(S * 0.008))

    # Soft halo behind the figure
    halo = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    hd = ImageDraw.Draw(halo)
    r = S * 0.30
    hd.ellipse((S / 2 - r, S / 2 - r, S / 2 + r, S / 2 + r), fill=SLATE + (150,))
    halo = halo.filter(ImageFilter.GaussianBlur(S * 0.09))
    halo.putalpha(Image.composite(halo.getchannel("A"), Image.new("L", (S, S), 0), mask))
    img = Image.alpha_composite(img, halo)
    d = ImageDraw.Draw(img)

    # Tesseract: outer and inner squares, corners joined
    c = S / 2
    outer = S * 0.285
    inner = S * 0.150
    lw_outer = int(S * 0.026)
    lw_inner = int(S * 0.020)
    lw_link = int(S * 0.016)
    o = [(c - outer, c - outer), (c + outer, c - outer), (c + outer, c + outer), (c - outer, c + outer)]
    i = [(c - inner, c - inner), (c + inner, c - inner), (c + inner, c + inner), (c - inner, c + inner)]
    for a, b in zip(o, i):  # links first, under the squares
        d.line((a, b), fill=ACCENT + (255,), width=lw_link)
    d.line(o + [o[0]], fill=MIST + (255,), width=lw_outer, joint="curve")
    d.line(i + [i[0]], fill=PRIMARY_DARK + (255,), width=lw_inner, joint="curve")

    # Equalizer bars inside the inner square
    bars = [0.42, 0.72, 0.96, 0.62, 0.36]
    n = len(bars)
    span = inner * 2 * 0.74
    gap = span * 0.07
    bw = (span - gap * (n - 1)) / n
    x0 = c - span / 2
    floor = c + inner * 0.74
    top_room = inner * 2 * 0.74
    for k, h in enumerate(bars):
        x = x0 + k * (bw + gap)
        y_top = floor - top_room * h
        bar = Image.new("RGBA", (S, S), (0, 0, 0, 0))
        bd = ImageDraw.Draw(bar)
        bd.rounded_rectangle((x, y_top, x + bw, floor), bw / 2, fill=LIGHT + (255,))
        # vertical tint: light on top, primary at the base
        grad = Image.new("RGBA", (S, S))
        gd = ImageDraw.Draw(grad)
        for yy in range(int(y_top), int(floor) + 1, 4):
            t = (yy - y_top) / max(1, floor - y_top)
            gd.rectangle((x, yy, x + bw, yy + 4), fill=lerp(LIGHT, PRIMARY_DARK, t) + (255,))
        img = Image.composite(grad, img, bar.getchannel("A"))
    d = ImageDraw.Draw(img)

    # Corner nodes
    for (x, y), rad, col in [(p, S * 0.030, LIGHT) for p in o] + [(p, S * 0.022, MIST) for p in i]:
        d.ellipse((x - rad, y - rad, x + rad, y + rad), fill=col + (255,))
        d.ellipse((x - rad * 0.45, y - rad * 0.45, x + rad * 0.45, y + rad * 0.45), fill=SURFACE + (255,))

    big = img.resize((1024, 1024), Image.LANCZOS)
    big.save(HERE / "tesseract_equalizer.png")
    big.resize((256, 256), Image.LANCZOS).save(HERE / "tesseract_equalizer_256.png")
    sizes = [(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)]
    img.resize((256, 256), Image.LANCZOS).save(HERE / "tesseract_equalizer.ico", sizes=sizes)
    print("ok")


if __name__ == "__main__":
    main()
