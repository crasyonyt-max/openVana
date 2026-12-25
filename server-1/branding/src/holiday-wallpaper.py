# openVana Server holiday wallpaper for Christmas and New Year 2027: northern lights over snowy
# hills, a lit tree, fireworks and falling snow, in the openVana Server colours.
# Usage: holiday-wallpaper.py OUT.jpg [WIDTH HEIGHT] [--login]   (needs python3-pil, python3-numpy, fonts-inter)
#   --login: the same scene without the greeting and a little darker, for the login screen
#            (the user list and password field sit in the middle)
import math, sys
import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

LOGIN = "--login" in sys.argv
ARGS = [a for a in sys.argv[1:] if a != "--login"]
OUT = ARGS[0]
W, H = (int(ARGS[1]), int(ARGS[2])) if len(ARGS) > 2 else (3840, 2160)
S = W / 3840                                   # everything is laid out for 3840x2160
DARK = (14, 59, 44); GREEN = (76, 219, 154); WHITE = (240, 240, 236); GOLD = (255, 204, 102); RED = (235, 84, 84)
F = "/usr/share/fonts/opentype/inter/%s.otf"
rng = np.random.default_rng(2027)


def glow(layer, radius, strength=1.0):
    """layer + its blurred copy (light that spreads)"""
    g = layer.filter(ImageFilter.GaussianBlur(radius * S))
    if strength != 1.0:
        a = np.asarray(g, dtype=np.float32); a[..., 3] *= strength
        g = Image.fromarray(np.clip(a, 0, 255).astype(np.uint8))
    return Image.alpha_composite(g, layer)


def over(base, layer):
    return Image.alpha_composite(base, layer)


# ---- sky: night gradient, dark green near the horizon ----
y = np.linspace(0, 1, H)[:, None]
top, bot = np.array([4, 9, 14], np.float32), np.array([12, 46, 40], np.float32)
sky = top + (bot - top) * (y ** 1.6)[..., None]
sky = np.broadcast_to(sky, (H, W, 3)).copy()

# ---- northern lights: soft green curtains along a wave ----
xs = np.linspace(0, 1, W)[None, :]
ys = np.linspace(0, 1, H)[:, None]
for k, (amp, base_y, width, col, alpha) in enumerate([
        (0.07, 0.30, 0.10, GREEN, 0.55), (0.05, 0.22, 0.06, (120, 255, 200), 0.35), (0.06, 0.38, 0.12, (60, 160, 190), 0.25)]):
    centre = base_y + amp * np.sin(xs * math.pi * (2.2 + k * 0.7) + k) + 0.02 * np.sin(xs * 23 + k * 3)
    d = (ys - centre) / width
    band = np.exp(-np.where(d > 0, d * 2.2, d * 0.6) ** 2)          # long rays upwards, sharp lower edge
    rays = 0.65 + 0.35 * np.sin(xs * 160 + k * 5) * np.sin(xs * 37 + k)
    fade = np.clip(np.sin(xs * math.pi) * 1.3, 0, 1)                 # weaker at the sides
    a = (band * rays * fade * alpha)[..., None]
    sky = sky * (1 - a) + np.array(col, np.float32) * a
img = Image.fromarray(np.clip(sky, 0, 255).astype(np.uint8)).convert("RGBA")

# ---- stars ----
st = Image.new("RGBA", (W, H), (0, 0, 0, 0)); d = ImageDraw.Draw(st)
for _ in range(int(1400 * S * S) + 200):
    x, yy = rng.random() * W, (rng.random() ** 1.5) * H * 0.62
    r = (0.6 + rng.random() * 1.6) * S
    d.ellipse([x - r, yy - r, x + r, yy + r], fill=(255, 255, 255, int(90 + rng.random() * 150)))
img = over(img, glow(st, 2, 0.8))

# ---- fireworks ----
def firework(cx, cy, radius, col, n=70):
    fw = Image.new("RGBA", (W, H), (0, 0, 0, 0)); d = ImageDraw.Draw(fw)
    for i in range(n):
        ang = 2 * math.pi * i / n + rng.random() * 0.05
        rr = radius * (0.75 + rng.random() * 0.35)
        steps = 14
        for s in range(steps):                                       # a trail of sparks, brighter outside
            t = (s + 1) / steps
            x = cx + math.cos(ang) * rr * t
            yy = cy + math.sin(ang) * rr * t + (t ** 2) * radius * 0.12   # drooping a little
            r = (1.2 + 3.2 * t) * S
            a = int(255 * (t ** 1.8))
            d.ellipse([x - r, yy - r, x + r, yy + r], fill=col + (a,))
    d.ellipse([cx - 10 * S, cy - 10 * S, cx + 10 * S, cy + 10 * S], fill=(255, 255, 255, 230))
    return glow(glow(fw, 6), 30, 0.7)

for cx, cy, r, c in [(2760, 360, 300, GREEN), (3360, 620, 210, GOLD), (2280, 640, 170, WHITE), (3500, 230, 130, RED)]:
    img = over(img, firework(cx * S, cy * S, r * S, c))

# ---- hills with snow ----
def hill(base, amp, freq, phase, col, shade):
    layer = Image.new("RGBA", (W, H), (0, 0, 0, 0)); d = ImageDraw.Draw(layer)
    pts = [(x, (base + amp * math.sin(x / W * math.pi * freq + phase) + amp * 0.35 * math.sin(x / W * 13 + phase * 2)) * S)
           for x in np.linspace(0, W, 400)]
    d.polygon(pts + [(W, H), (0, H)], fill=col + (255,))
    a = np.asarray(layer, dtype=np.float32)                          # light from above: brighter ridge
    yy = np.arange(H)[:, None]
    ridge = np.interp(np.arange(W), [p[0] for p in pts], [p[1] for p in pts])[None, :]
    k = np.clip(1 - (yy - ridge) / (260 * S), 0, 1) * shade
    a[..., :3] = a[..., :3] * (1 - k[..., None] * 0.0) + (np.array(WHITE) - a[..., :3]) * k[..., None]
    return Image.fromarray(np.clip(a, 0, 255).astype(np.uint8)), pts

far, far_pts = hill(1640, 60, 2.3, 0.4, (70, 96, 110), 0.35)
img = over(img, far)

# pines on the far hill
pn = Image.new("RGBA", (W, H), (0, 0, 0, 0)); d = ImageDraw.Draw(pn)
ridge_y = lambda x: np.interp(x, [p[0] for p in far_pts], [p[1] for p in far_pts])
for _ in range(60):
    x = rng.random() * W
    if 300 * S < x < 1900 * S and rng.random() < 0.7:               # keep the text area calmer
        continue
    h = (60 + rng.random() * 110) * S; b = ridge_y(x) + 20 * S
    for t in range(3):
        w = h * (0.45 - t * 0.1); top_y = b - h * (0.45 + t * 0.28)
        d.polygon([(x - w, b - h * t * 0.25), (x + w, b - h * t * 0.25), (x, top_y)], fill=(12, 40, 34, 255))
img = over(img, pn)

near, near_pts = hill(1880, 70, 1.4, 2.2, (178, 204, 214), 0.75)
img = over(img, near)

# ---- the tree (right of centre, on the near hill) ----
tx = 2560 * S; tb = float(np.interp(tx, [p[0] for p in near_pts], [p[1] for p in near_pts])) + 30 * S
tr = Image.new("RGBA", (W, H), (0, 0, 0, 0)); d = ImageDraw.Draw(tr)
d.rectangle([tx - 26 * S, tb - 70 * S, tx + 26 * S, tb + 10 * S], fill=(70, 44, 30, 255))
th = 760 * S
tiers = 5
for t in range(tiers):
    yb = tb - 60 * S - t * th / (tiers + 0.6)
    w = (330 - t * 52) * S
    yt = yb - th / (tiers - 1.2)
    d.polygon([(tx - w, yb), (tx + w, yb), (tx, yt)], fill=(16, 92, 62, 255))
    d.polygon([(tx - w, yb), (tx - w * 0.15, yb), (tx, yt)], fill=(22, 118, 80, 255))      # lit side
    d.line([(tx - w, yb), (tx + w, yb)], fill=(220, 236, 240, 255), width=int(12 * S))     # snow on the branches
star_y = tb - 60 * S - th - 40 * S
img = over(img, tr)

lights = Image.new("RGBA", (W, H), (0, 0, 0, 0)); d = ImageDraw.Draw(lights)
for g in range(6):                                                   # garlands of lights
    y0 = star_y + 170 * S + g * 115 * S
    half = 40 * S + (y0 - star_y) * 0.36
    for i in range(11):
        t = i / 10
        x = tx - half + 2 * half * t
        yy = y0 + math.sin(t * math.pi) * 40 * S + t * 28 * S
        col = [GOLD, RED, GREEN, WHITE, (120, 200, 255)][(i + g) % 5]
        r = 9 * S
        d.ellipse([x - r, yy - r, x + r, yy + r], fill=col + (255,))
img = over(img, glow(glow(lights, 5), 22, 0.8))

sp = Image.new("RGBA", (W, H), (0, 0, 0, 0)); d = ImageDraw.Draw(sp)  # the star on top
pts = []
for i in range(10):
    ang = -math.pi / 2 + i * math.pi / 5
    r = (70 if i % 2 == 0 else 30) * S
    pts.append((tx + math.cos(ang) * r, star_y + math.sin(ang) * r))
d.polygon(pts, fill=GOLD + (255,))
img = over(img, glow(glow(sp, 12), 60, 0.9))

if not LOGIN:
    # ---- greeting ----
    tx0, ty0 = 360 * S, 610 * S
    txt = Image.new("RGBA", (W, H), (0, 0, 0, 0)); d = ImageDraw.Draw(txt)
    big = ImageFont.truetype(F % "InterDisplay-Black", int(560 * S))
    d.text((tx0, ty0), "2027", font=big, fill=(255, 255, 255, 255))
    a = np.asarray(txt, dtype=np.float32)                                # white -> green gradient inside the letters
    g = np.clip((np.arange(H)[:, None] - ty0 - 120 * S) / (520 * S), 0, 1)[..., None]
    a[..., :3] = np.array(WHITE) * (1 - g) + np.array(GREEN) * g
    txt = Image.fromarray(np.clip(a, 0, 255).astype(np.uint8))
    img = over(img, glow(txt, 40, 0.55))

    t2 = Image.new("RGBA", (W, H), (0, 0, 0, 0)); d = ImageDraw.Draw(t2)
    med = ImageFont.truetype(F % "Inter-Medium", int(104 * S))
    d.text((tx0 + 16 * S, ty0 + 690 * S), "Merry Christmas", font=med, fill=WHITE + (255,))
    d.text((tx0 + 16 * S, ty0 + 830 * S), "& a Happy New Year", font=med, fill=GREEN + (255,))
    img = over(img, glow(t2, 14, 0.5))

    logo = Image.new("RGBA", (W, H), (0, 0, 0, 0)); d = ImageDraw.Draw(logo)
    sm = ImageFont.truetype(F % "Inter-Regular", int(58 * S)); smb = ImageFont.truetype(F % "Inter-Bold", int(58 * S))
    x, yy = tx0 + 20 * S, ty0 + 1010 * S
    for s, f, c in [("open", sm, (40, 60, 64)), ("Vana", smb, (20, 110, 76)), (" Server 1.0", sm, (40, 60, 64))]:
        d.text((x, yy), s, font=f, fill=c + (255,)); x += f.getlength(s)
    img = over(img, logo)

# ---- falling snow: far flakes small and sharp, near flakes big and soft ----
for count, rmin, rmax, blur, alpha in [(900, 1.5, 3.5, 0.6, 200), (260, 4, 8, 2.5, 220), (40, 12, 22, 7, 170)]:
    sn = Image.new("RGBA", (W, H), (0, 0, 0, 0)); d = ImageDraw.Draw(sn)
    for _ in range(int(count * S * S) + 10):
        x, yy = rng.random() * W, rng.random() * H
        r = (rmin + rng.random() * (rmax - rmin)) * S
        d.ellipse([x - r, yy - r, x + r, yy + r], fill=(255, 255, 255, int(alpha * (0.5 + rng.random() * 0.5))))
    img = over(img, sn.filter(ImageFilter.GaussianBlur(blur * S)))

if LOGIN:                                                            # calmer behind the login dialog
    img = Image.blend(img, Image.new("RGBA", (W, H), (2, 8, 10, 255)), 0.28)

img.convert("RGB").save(OUT, quality=92, optimize=True)      # .jpg keeps the ISO small
print(f"{OUT}: {W}x{H}")
