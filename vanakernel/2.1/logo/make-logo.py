#!/usr/bin/env python3
"""Draw the VanaKernel boot logo and write it in the formats Linux wants:
   logo_vanakernel_clut224.ppm (framebuffer console, <= 224 colours, ASCII PPM)
   logo_vanakernel_mono.pbm    (DRM panic screen, black and white, ASCII PBM)
   usage: make-logo.py OUTDIR [preview.png]"""
import sys
from PIL import Image, ImageDraw

def pixels(im):
    return list(im.get_flattened_data() if hasattr(im, "get_flattened_data") else im.getdata())


S = 4                      # draw big, scale down for smooth edges
W, H = 100, 100
img = Image.new("RGB", (W * S, H * S), (0, 0, 0))
d = ImageDraw.Draw(img)

# sun: gradient yellow -> pink with horizontal cut stripes
cx, cy, r = W * S // 2, int(H * S * 0.46), int(W * S * 0.36)
for y in range(cy - r, cy + r):
    t = (y - (cy - r)) / (2 * r)
    col = (255, int(214 - 150 * t), int(70 + 130 * t))
    dx = int((r * r - (y - cy) ** 2) ** 0.5)
    d.line([(cx - dx, y), (cx + dx, y)], fill=col)
for i in range(5):                                   # stripes get thicker towards the bottom
    y = cy + int(r * 0.12) + i * int(r * 0.17)
    d.rectangle([cx - r, y, cx + r, y + 3 * S + i * S], fill=(0, 0, 0))

# horizon + neon grid
hy = int(H * S * 0.80)
d.rectangle([0, hy, W * S, hy + 2 * S], fill=(255, 60, 200))
for k in range(-6, 7):
    d.line([(cx, hy), (cx + k * 26 * S, H * S)], fill=(40, 220, 255), width=S)
for j, y in enumerate([hy + 5 * S, hy + 11 * S, hy + 19 * S]):
    d.line([(0, y), (W * S, y)], fill=(40, 220, 255), width=S)

# the V (VanaKernel), cyan with a white core, over the sun
v = [(cx - int(r * 0.78), cy - int(r * 0.70)), (cx, cy + int(r * 0.78)), (cx + int(r * 0.78), cy - int(r * 0.70))]
d.line(v, fill=(10, 0, 30), width=17 * S, joint="curve")
d.line(v, fill=(40, 220, 255), width=11 * S, joint="curve")
d.line(v, fill=(235, 255, 255), width=4 * S, joint="curve")

small = img.resize((W, H), Image.LANCZOS)
pal = small.quantize(colors=200, method=Image.Quantize.MEDIANCUT).convert("RGB")
out = sys.argv[1]
with open(f"{out}/logo_vanakernel_clut224.ppm", "w") as f:
    f.write(f"P3\n# VanaKernel boot logo\n{W} {H}\n255\n")
    px = pixels(pal)
    for i in range(0, len(px), 4):
        f.write(" ".join(f"{r:3d} {g:3d} {b:3d}" for r, g, b in px[i:i + 4]) + "\n")
mono = small.convert("L")
with open(f"{out}/logo_vanakernel_mono.pbm", "w") as f:
    f.write(f"P1\n# VanaKernel panic logo\n{W} {H}\n")
    m = [0 if p > 60 else 1 for p in pixels(mono)]          # PBM: 1 = black, 0 = white (lit)
    for y in range(H):
        f.write(" ".join(str(b) for b in m[y * W:(y + 1) * W]) + "\n")
if len(sys.argv) > 2:
    pal.resize((W * 3, H * 3), Image.NEAREST).save(sys.argv[2])
print("colours:", len(set(pixels(pal))))
