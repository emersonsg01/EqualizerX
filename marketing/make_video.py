"""Cinematic 30 s promo for Tesseract Equalizer, in 16:9 and 9:16.

Every frame is drawn here (Pillow + numpy) and piped to ffmpeg:
  1. "Tesseract Studio apresenta:"   2. title reveal with a rotating 4D tesseract
  3. four feature shots (real app screenshots)   4. platforms   5. end card + credits

    python make_video.py 16x9|9x16 out.mp4 soundtrack.wav
"""
import math
import subprocess
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

FMT = sys.argv[1] if len(sys.argv) > 1 else "16x9"
OUT = sys.argv[2] if len(sys.argv) > 2 else f"TesseractEqualizer_{FMT}.mp4"
AUDIO = sys.argv[3] if len(sys.argv) > 3 else "soundtrack.wav"
W, H = (1920, 1080) if FMT == "16x9" else (1080, 1920)
VERTICAL = H > W
FPS = 30
DUR = 30.0
FRAMES = int(FPS * DUR)
HERE = Path(__file__).parent
SHOTS = HERE / "shots"

# Timeline (seconds) - keep in sync with make_soundtrack.py
INTRO_END = 4.25
TITLE_END = 8.5
FEATURE_LEN = 3.25
PLATFORMS = 21.5
END = 25.5

# Project identity (Dark Futuristic, spec 12.2)
BG = (5, 8, 14)
CYAN = (34, 211, 238)
VIOLET = (139, 92, 246)
ELECTRIC = (59, 130, 246)
TEXT = (230, 237, 247)
MUTED = (125, 139, 163)

FONTS = Path("C:/Windows/Fonts")


def font(name, size):
    for candidate in (FONTS / name, Path.home() / "AppData/Local/Microsoft/Windows/Fonts" / name):
        if candidate.exists():
            return ImageFont.truetype(str(candidate), size)
    return ImageFont.truetype("segoeui.ttf", size)


S = 1.0 if not VERTICAL else 1.0
F_TITLE = font("Inter-SemiBold.ttf", 132 if not VERTICAL else 112)
F_H1 = font("Inter-SemiBold.ttf", 76 if not VERTICAL else 72)
F_BODY = font("Inter-Regular.ttf", 36 if not VERTICAL else 40)
F_SMALL = font("Inter-Regular.ttf", 28 if not VERTICAL else 32)
F_STUDIO = font("bahnschrift.ttf", 54 if not VERTICAL else 60)
F_TILE = font("Inter-Medium.ttf", 40 if not VERTICAL else 44)


# ------------------------------------------------------------------ helpers
def clamp(x, a=0.0, b=1.0):
    return max(a, min(b, x))


def ease(x):  # easeInOutCubic
    x = clamp(x)
    return 4 * x * x * x if x < 0.5 else 1 - (-2 * x + 2) ** 3 / 2


def ease_out(x):
    x = clamp(x)
    return 1 - (1 - x) ** 3


def window(t, start, end, fade_in=0.5, fade_out=0.5):
    """0..1 visibility of something shown between start and end."""
    if t < start or t > end:
        return 0.0
    return min(clamp((t - start) / fade_in) if fade_in else 1, clamp((end - t) / fade_out) if fade_out else 1)


def glow(layer, radius, strength=1.0):
    """Bloom: blur at quarter resolution (fast), add to the layer."""
    small = layer.resize((layer.width // 4, layer.height // 4), Image.BILINEAR)
    small = small.filter(ImageFilter.GaussianBlur(radius / 4))
    big = small.resize(layer.size, Image.BILINEAR)
    if strength != 1.0:
        big = Image.eval(big, lambda v: min(255, int(v * strength)))
    return ImageChops.add(layer, big)


def text_center(draw, xy, text, fnt, fill, spacing=0, anchor="mm"):
    if spacing:
        # Manual letter spacing (tracking)
        widths = [draw.textlength(c, font=fnt) for c in text]
        total = sum(widths) + spacing * (len(text) - 1)
        x = xy[0] - total / 2
        for c, w in zip(text, widths):
            draw.text((x, xy[1]), c, font=fnt, fill=fill, anchor="lm")
            x += w + spacing
    else:
        draw.text(xy, text, font=fnt, fill=fill, anchor=anchor)


def wrap(draw, text, fnt, max_width):
    words, lines, line = text.split(), [], ""
    for w in words:
        test = (line + " " + w).strip()
        if draw.textlength(test, font=fnt) <= max_width:
            line = test
        else:
            lines.append(line)
            line = w
    if line:
        lines.append(line)
    return lines


def with_alpha(color, a):
    return tuple(int(c * a) for c in color)


# ------------------------------------------------------------------ background
rng = np.random.default_rng(3)
STARS = rng.random((260, 4))  # x, y, depth, phase


def background(t):
    img = Image.new("RGB", (W, H), BG)
    d = ImageDraw.Draw(img)
    # Soft nebula gradients that drift slowly
    for i, (col, r, speed) in enumerate(((ELECTRIC, 0.55, 0.05), (VIOLET, 0.45, -0.04), (CYAN, 0.35, 0.03))):
        cx = W * (0.5 + 0.32 * math.sin(t * speed * 2 * math.pi + i * 2.1))
        cy = H * (0.5 + 0.28 * math.cos(t * speed * 2 * math.pi + i * 1.3))
        rad = max(W, H) * r
        d.ellipse((cx - rad, cy - rad, cx + rad, cy + rad), fill=with_alpha(col, 0.10))
    img = img.resize((W // 8, H // 8), Image.BILINEAR).filter(ImageFilter.GaussianBlur(14)).resize((W, H), Image.BILINEAR)
    d = ImageDraw.Draw(img)
    # Particles drifting towards the camera
    for x, y, z, ph in STARS:
        depth = (z + t * 0.035) % 1.0
        scale = 0.25 + depth * 1.6
        px = W / 2 + (x - 0.5) * W * scale
        py = H / 2 + (y - 0.5) * H * scale
        if 0 <= px < W and 0 <= py < H:
            b = int(40 + 140 * depth * (0.6 + 0.4 * math.sin(t * 2 + ph * 6)))
            s = 0.6 + depth * 2.2
            d.ellipse((px - s, py - s, px + s, py + s), fill=(b // 2, b, min(255, b + 30)))
    return img


# ------------------------------------------------------------------ tesseract (4D hypercube)
VERTS4 = np.array([[(i >> k) & 1 for k in range(4)] for i in range(16)], dtype=float) * 2 - 1
EDGES = [(i, j) for i in range(16) for j in range(i + 1, 16) if bin(i ^ j).count("1") == 1]


def project(angle_a, angle_b, angle_c, size, cx, cy):
    v = VERTS4.copy()

    def rot(a, i, j):
        c, s = math.cos(a), math.sin(a)
        vi, vj = v[:, i].copy(), v[:, j].copy()
        v[:, i], v[:, j] = c * vi - s * vj, s * vi + c * vj

    rot(angle_a, 0, 3)  # XW
    rot(angle_b, 1, 2)  # YZ
    rot(angle_c, 0, 2)  # XZ
    w = 1 / (2.6 - v[:, 3])
    p3 = v[:, :3] * w[:, None]
    z = 1 / (3.2 - p3[:, 2])
    pts = np.stack([cx + p3[:, 0] * z * size, cy + p3[:, 1] * z * size], axis=1)
    return pts, p3[:, 2]


def draw_tesseract(img, t, size, cx, cy, alpha=1.0, progress=1.0, speed=1.0, bloom=18):
    layer = Image.new("RGB", (W, H), (0, 0, 0))
    d = ImageDraw.Draw(layer)
    pts, depth = project(t * 0.55 * speed, t * 0.35 * speed + 0.6, 0.35 + t * 0.12 * speed, size, cx, cy)
    n = len(EDGES)
    for k, (i, j) in enumerate(EDGES):
        local = clamp(progress * n - k * 0.55)  # edges draw on one after another
        if local <= 0:
            continue
        a, b = pts[i], pts[j]
        e = (a[0] + (b[0] - a[0]) * local, a[1] + (b[1] - a[1]) * local)
        mix = clamp((depth[i] + depth[j]) / 2 * 0.9 + 0.5)
        col = tuple(int((CYAN[c] * mix + VIOLET[c] * (1 - mix)) * alpha) for c in range(3))
        d.line((a[0], a[1], e[0], e[1]), fill=col, width=max(2, int(size / 110)))
    for k, (x, y) in enumerate(pts):
        if progress >= 1 or k < progress * 16:
            r = max(3, size / 70)
            d.ellipse((x - r, y - r, x + r, y + r), fill=with_alpha((235, 245, 255), alpha))
    layer = glow(layer, bloom, 1.3)
    return ImageChops.add(img, layer)


# ------------------------------------------------------------------ screenshots
def load_shot(name, crop_sidebar=True):
    im = Image.open(SHOTS / name).convert("RGB")
    if crop_sidebar:
        im = im.crop((236, 0, im.width, im.height))  # hide the sidebar (old product name)
    return im


FEATURES = [
    ("page4.png", "EQ de 16 bandas", "Gráfico ou paramétrico, por dispositivo, sem estalos."),
    ("page2.png", "Várias saídas ao mesmo tempo", "Fone Bluetooth, TV e caixas, cada um no seu formato, sincronizados."),
    ("page6.png", "Áudio espacial 3D", "HRTF binaural, sala virtual e 5.1/7.1 virtualizados nos fones."),
    ("page5.png", "Efeitos e plugins VST3", "Graves, agudos, surround, compressor, limitador e VST3 isolados."),
]
SHOT_IMAGES = [load_shot(f) for f, _, _ in FEATURES]
if VERTICAL:  # portrait framing: the left part of each screen, taller than wide
    SHOT_IMAGES = [im.crop((0, 0, int(im.width * 0.64), im.height)) for im in SHOT_IMAGES]


def rounded(im, radius):
    mask = Image.new("L", im.size, 0)
    ImageDraw.Draw(mask).rounded_rectangle((0, 0, im.width - 1, im.height - 1), radius, fill=255)
    return mask


def shot_card(img, shot, t_local, box_w, center, alpha):
    """Screenshot as a floating glass card with a slow push-in and a light sweep."""
    scale = 1.0 + 0.06 * t_local / FEATURE_LEN
    w = int(box_w * scale)
    h = int(shot.height * w / shot.width)
    card = shot.resize((w, h), Image.LANCZOS)
    # Light sweep across the card
    sweep = Image.new("L", (w, h), 0)
    sx = int((t_local / FEATURE_LEN * 1.6 - 0.3) * w)
    ImageDraw.Draw(sweep).polygon([(sx, 0), (sx + w * 0.07, 0), (sx - h * 0.25 + w * 0.07, h), (sx - h * 0.25, h)], fill=20)
    card = Image.composite(Image.new("RGB", (w, h), (255, 255, 255)), card, sweep)
    x = int(center[0] - w / 2)
    y = int(center[1] - h / 2 + (1 - ease_out(t_local / 0.8)) * 60)
    # Glow frame behind the card
    frame = Image.new("RGB", (W, H), (0, 0, 0))
    ImageDraw.Draw(frame).rounded_rectangle((x - 3, y - 3, x + w + 3, y + h + 3), 26, outline=with_alpha(CYAN, alpha), width=4)
    img = ImageChops.add(img, glow(frame, 40, 1.0))
    mask = rounded(card, 22)
    mask = Image.eval(mask, lambda v: int(v * alpha))
    img.paste(card, (x, y), mask)
    return img


# ------------------------------------------------------------------ scenes
def scene_intro(img, t):
    """0 - 4.25 s: Tesseract Studio apresenta:"""
    a = window(t, 0.2, INTRO_END, 0.8, 0.6)
    cy = H * (0.40 if not VERTICAL else 0.42)
    img = draw_tesseract(img, t, 260 if not VERTICAL else 300, W / 2, cy - (40 if not VERTICAL else 60),
                         alpha=a, progress=ease(t / 2.2), speed=0.8)
    d = ImageDraw.Draw(img)
    ta = window(t, 1.3, INTRO_END, 0.9, 0.6)
    spacing = int(18 + 30 * (1 - ease_out((t - 1.3) / 2.0)))
    ty = cy + (230 if not VERTICAL else 290)
    text_center(d, (W / 2, ty), "TESSERACT STUDIO", F_STUDIO, with_alpha(TEXT, ta), spacing=spacing)
    pa = window(t, 2.3, INTRO_END, 0.7, 0.6)
    text_center(d, (W / 2, ty + 80), "apresenta:", F_BODY, with_alpha(CYAN, pa))
    return img


def scene_title(img, t):
    """4.25 - 8.5 s: title reveal."""
    lt = t - INTRO_END
    a = window(t, INTRO_END, TITLE_END, 0.15, 0.5)
    flash = max(0.0, 1 - lt / 0.5)
    speed = 1.0 + 3.0 * max(0.0, 1 - lt / 1.2)
    size = (430 if not VERTICAL else 470) * (0.85 + 0.15 * ease_out(lt / 1.0))
    cy = H * (0.36 if not VERTICAL else 0.34)
    img = draw_tesseract(img, t * speed if lt < 1.2 else t + 3.0 * 1.2, size, W / 2, cy, alpha=a * 0.9,
                         speed=1.0, bloom=26)
    d = ImageDraw.Draw(img)
    # Title revealed left to right
    title = "Tesseract Equalizer"
    tw = d.textlength(title, font=F_TITLE)
    ty = cy + size * 0.68
    reveal = ease_out((lt - 0.25) / 1.0)
    layer = Image.new("RGB", (W, H), (0, 0, 0))
    ld = ImageDraw.Draw(layer)
    if VERTICAL and tw > W * 0.9:
        ld.text((W / 2, ty - 62), "Tesseract", font=F_TITLE, fill=with_alpha(TEXT, a), anchor="mm")
        ld.text((W / 2, ty + 62), "Equalizer", font=F_TITLE, fill=with_alpha(TEXT, a), anchor="mm")
        ty += 62
    else:
        ld.text((W / 2, ty), title, font=F_TITLE, fill=with_alpha(TEXT, a), anchor="mm")
    mask = Image.new("L", (W, H), 0)
    ImageDraw.Draw(mask).rectangle((0, 0, int(W * reveal), H), fill=255)
    layer = Image.composite(layer, Image.new("RGB", (W, H)), mask)
    img = ImageChops.add(img, glow(layer, 20, 0.6))
    d = ImageDraw.Draw(img)
    sa = window(t, INTRO_END + 1.3, TITLE_END, 0.6, 0.5)
    sub_y = ty + (110 if not VERTICAL else 130)
    for i, line in enumerate(wrap(d, "Equalização e roteamento de áudio profissional", F_BODY, W * 0.86)):
        text_center(d, (W / 2, sub_y + i * 52), line, F_BODY, with_alpha(MUTED, sa))
    ca = window(t, INTRO_END + 2.0, TITLE_END, 0.6, 0.5)
    text_center(d, (W / 2, sub_y + (80 if not VERTICAL else 150)), "Seu som, em todas as saídas.", F_H1 if VERTICAL else F_BODY,
                with_alpha(CYAN, ca))
    if flash > 0:  # light burst on the hit
        burst = Image.new("RGB", (W, H), (0, 0, 0))
        r = max(W, H) * (0.2 + lt * 1.2)
        ImageDraw.Draw(burst).ellipse((W / 2 - r, cy - r, W / 2 + r, cy + r), fill=with_alpha((180, 230, 255), flash * 0.5))
        img = ImageChops.add(img, burst.filter(ImageFilter.GaussianBlur(60)))
    return img


def scene_features(img, t):
    """8.5 - 21.5 s: four app shots."""
    k = int((t - TITLE_END) // FEATURE_LEN)
    if k < 0 or k > 3:
        return img
    lt = t - TITLE_END - k * FEATURE_LEN
    a = min(clamp(lt / 0.35), clamp((FEATURE_LEN - lt) / 0.35))
    shot = SHOT_IMAGES[k]
    _, title, subtitle = FEATURES[k]
    d = ImageDraw.Draw(img)
    if not VERTICAL:
        left = k % 2 == 0
        card_center = (W * (0.62 if left else 0.38), H * 0.53)
        img = shot_card(img, shot, lt, int(W * 0.56), card_center, a)
        d = ImageDraw.Draw(img)
        tx = W * (0.06 if left else 0.70)
        slide = (1 - ease_out(lt / 0.7)) * (-50 if left else 50)
        d.text((tx + slide, H * 0.42), f"0{k + 1}", font=F_SMALL, fill=with_alpha(CYAN, a))
        lines = wrap(d, title, F_H1, W * 0.26)
        for i, line in enumerate(lines):
            d.text((tx + slide, H * 0.47 + i * 86), line, font=F_H1, fill=with_alpha(TEXT, a))
        sy = H * 0.47 + len(lines) * 86 + 20
        for i, line in enumerate(wrap(d, subtitle, F_SMALL, W * 0.25)):
            d.text((tx + slide, sy + i * 40), line, font=F_SMALL, fill=with_alpha(MUTED, a))
    else:
        img = shot_card(img, shot, lt, int(W * 0.84), (W / 2, H * 0.355), a)
        d = ImageDraw.Draw(img)
        slide = (1 - ease_out(lt / 0.7)) * 40
        text_center(d, (W / 2, H * 0.685 + slide), f"0{k + 1}", F_SMALL, with_alpha(CYAN, a))
        lines = wrap(d, title, F_H1, W * 0.86)
        for i, line in enumerate(lines):
            text_center(d, (W / 2, H * 0.73 + slide + i * 86), line, F_H1, with_alpha(TEXT, a))
        sy = H * 0.73 + len(lines) * 86 + 30 + slide
        for i, line in enumerate(wrap(d, subtitle, F_BODY, W * 0.84)):
            text_center(d, (W / 2, sy + i * 52), line, F_BODY, with_alpha(MUTED, a))
    return img


PLATFORM_LIST = [("Windows", "app + serviço"), ("Android", "player com EQ"), ("Android TV", "e Fire TV"), ("LG webOS", "TVs LG")]


def scene_platforms(img, t):
    """21.5 - 25.5 s: platforms."""
    lt = t - PLATFORMS
    a = window(t, PLATFORMS, END, 0.4, 0.45)
    d = ImageDraw.Draw(img)
    head_y = H * (0.24 if not VERTICAL else 0.22)
    text_center(d, (W / 2, head_y), "Em todas as telas", F_H1, with_alpha(TEXT, a))
    if not VERTICAL:
        tile_w, tile_h, gap = 360, 190, 36
        xs = [W / 2 + (i - 1.5) * (tile_w + gap) for i in range(4)]
        ys = [H * 0.50] * 4
    else:
        tile_w, tile_h, gap = 440, 230, 40
        xs = [W / 2 + (-0.5 if i % 2 == 0 else 0.5) * (tile_w + gap) for i in range(4)]
        ys = [H * 0.40 + (i // 2) * (tile_h + gap) for i in range(4)]
    layer = Image.new("RGB", (W, H), (0, 0, 0))
    ld = ImageDraw.Draw(layer)
    for i, ((name, sub), x, y) in enumerate(zip(PLATFORM_LIST, xs, ys)):
        ta = a * ease_out((lt - 0.15 - i * 0.18) / 0.5)
        if ta <= 0:
            continue
        dy = (1 - ease_out((lt - 0.15 - i * 0.18) / 0.5)) * 40
        box = (x - tile_w / 2, y - tile_h / 2 + dy, x + tile_w / 2, y + tile_h / 2 + dy)
        d.rounded_rectangle(box, 24, fill=with_alpha((14, 22, 34), ta), outline=with_alpha((40, 55, 78), ta), width=2)
        ld.rounded_rectangle(box, 24, outline=with_alpha(CYAN, ta * 0.7), width=3)
        text_center(d, (x, y - 18 + dy), name, F_TILE, with_alpha(TEXT, ta))
        text_center(d, (x, y + 36 + dy), sub, F_SMALL, with_alpha(MUTED, ta))
    img = ImageChops.add(img, glow(layer, 24, 0.8))
    d = ImageDraw.Draw(img)
    la = window(t, PLATFORMS + 1.2, END, 0.6, 0.45)
    foot_y = H * (0.74 if not VERTICAL else 0.72)
    for i, line in enumerate(wrap(d, "Controle remoto pelo celular e pela TV · Tesseract Player integrado", F_BODY, W * 0.86)):
        text_center(d, (W / 2, foot_y + i * 54), line, F_BODY, with_alpha(CYAN, la))
    return img


def scene_end(img, t):
    """25.5 - 30 s: end card with credits."""
    lt = t - END
    a = window(t, END, DUR, 0.5, 0.7)
    flash = max(0.0, 1 - lt / 0.45)
    cy = H * (0.34 if not VERTICAL else 0.24)
    img = draw_tesseract(img, t, 220 if not VERTICAL else 280, W / 2, cy, alpha=a, speed=0.6, bloom=22)
    d = ImageDraw.Draw(img)
    ty = cy + (210 if not VERTICAL else 260)
    if VERTICAL:
        text_center(d, (W / 2, ty), "Tesseract", F_TITLE, with_alpha(TEXT, a))
        text_center(d, (W / 2, ty + 124), "Equalizer", F_TITLE, with_alpha(TEXT, a))
        ty += 124
    else:
        text_center(d, (W / 2, ty), "Tesseract Equalizer", F_TITLE, with_alpha(TEXT, a))
    text_center(d, (W / 2, ty + 100), "Seu som, em todas as saídas.", F_BODY, with_alpha(MUTED, a))
    ca = window(t, END + 0.9, DUR, 0.7, 0.7)
    cred_y = H * (0.80 if not VERTICAL else 0.66)  # above the Reels/TikTok caption area
    text_center(d, (W / 2, cred_y), "CRÉDITOS", F_SMALL, with_alpha(CYAN, ca), spacing=8)
    text_center(d, (W / 2, cred_y + 58), "Tesseract Studio / Emerson de Souza Gonçalves",
                F_BODY if not VERTICAL else F_SMALL, with_alpha(TEXT, ca))
    text_center(d, (W / 2, cred_y + 112), "portifolio-henna-omega.vercel.app", F_SMALL, with_alpha(MUTED, ca))
    if flash > 0:
        burst = Image.new("RGB", (W, H), (0, 0, 0))
        r = max(W, H) * (0.15 + lt)
        ImageDraw.Draw(burst).ellipse((W / 2 - r, cy - r, W / 2 + r, cy + r), fill=with_alpha((170, 225, 255), flash * 0.45))
        img = ImageChops.add(img, burst.filter(ImageFilter.GaussianBlur(70)))
    return img


# ------------------------------------------------------------------ finishing
yy, xx = np.mgrid[0:H, 0:W]
VIGNETTE = (1 - 0.55 * (((xx - W / 2) / (W / 2)) ** 2 + ((yy - H / 2) / (H / 2)) ** 2) ** 1.4).clip(0.25, 1)[..., None]
GRAIN = np.random.default_rng(11).normal(0, 1, (8, H, W, 1)).astype(np.float32) * 5


def finish(img, frame, t):
    arr = np.asarray(img, dtype=np.float32) * VIGNETTE + GRAIN[frame % 8]
    # Letterbox bars slide in for the 16:9 cinematic feel
    if not VERTICAL:
        bar = int(H * 0.06)
        arr[:bar] *= 0.0
        arr[-bar:] *= 0.0
    fade = min(clamp(t / 0.6), clamp((DUR - t) / 0.6))
    arr *= fade
    return np.clip(arr, 0, 255).astype(np.uint8)


def render_frame(frame):
    t = frame / FPS
    img = background(t)
    if t < INTRO_END:
        img = scene_intro(img, t)
    elif t < TITLE_END:
        img = scene_title(img, t)
    elif t < PLATFORMS:
        img = scene_features(img, t)
    elif t < END:
        img = scene_platforms(img, t)
    else:
        img = scene_end(img, t)
    return finish(img, frame, t)


def main():
    if "--still" in sys.argv:  # preview frames: --still 2.0,6.0,...
        times = [float(x) for x in sys.argv[sys.argv.index("--still") + 1].split(",")]
        for tt in times:
            Image.fromarray(render_frame(int(tt * FPS))).save(HERE / f"preview_{FMT}_{tt:05.2f}.png")
        return
    cmd = ["ffmpeg", "-y", "-loglevel", "error", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{W}x{H}",
           "-r", str(FPS), "-i", "-", "-i", AUDIO, "-map", "0:v", "-map", "1:a",
           "-c:v", "libx264", "-preset", "slow", "-crf", "18", "-pix_fmt", "yuv420p", "-profile:v", "high",
           "-movflags", "+faststart", "-c:a", "aac", "-b:a", "256k", "-shortest",
           "-metadata", "title=Tesseract Equalizer",
           "-metadata", "artist=Tesseract Studio / Emerson de Souza Gonçalves",
           "-metadata", "comment=https://portifolio-henna-omega.vercel.app/", OUT]
    proc = subprocess.Popen(cmd, stdin=subprocess.PIPE)
    for frame in range(FRAMES):
        proc.stdin.write(render_frame(frame).tobytes())
        if frame % 90 == 0:
            print(f"{FMT}: {frame}/{FRAMES}", flush=True)
    proc.stdin.close()
    proc.wait()
    print("ok", OUT)


if __name__ == "__main__":
    main()
