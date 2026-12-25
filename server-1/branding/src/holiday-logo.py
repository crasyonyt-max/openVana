# openVana Server logo with a Santa hat, for the login screen during the holidays 2026/27.
# Usage: holiday-logo.py VENDOR-LOGOS-DIR OUT.png   (needs python3-pil)
# Starts from logo-text-version-256.png (made by vendor-logos.py) and puts the hat on the icon.
import sys
from PIL import Image, ImageDraw, ImageFilter

src = Image.open(f"{sys.argv[1]}/logo-text-version-256.png").convert("RGBA")
H = src.height                                   # 256; the icon is a 0.8*H square, centred vertically
icon = int(H * 0.8); iy = (H - icon) // 2
PAD = int(H * 0.30)                              # room above the icon for the tip of the hat
out = Image.new("RGBA", (src.width, H + PAD), (0, 0, 0, 0))
out.paste(src, (0, PAD), src)

K = 4                                            # draw big, scale down: smooth edges
hw, hh = 190 * K, 150 * K
hat = Image.new("RGBA", (hw, hh), (0, 0, 0, 0)); d = ImageDraw.Draw(hat)
RED, DARKRED, WHITE = (214, 48, 49, 255), (160, 28, 34, 255), (246, 246, 242, 255)
# the cap: from the brim up to a tip that flops over to the right
d.polygon([(18 * K, 118 * K), (150 * K, 118 * K), (138 * K, 70 * K), (112 * K, 36 * K), (150 * K, 30 * K),
           (172 * K, 52 * K), (164 * K, 22 * K), (118 * K, 14 * K), (70 * K, 34 * K)], fill=RED)
d.polygon([(110 * K, 118 * K), (150 * K, 118 * K), (138 * K, 70 * K), (112 * K, 36 * K), (104 * K, 60 * K)], fill=DARKRED)
d.rounded_rectangle([6 * K, 104 * K, 162 * K, 136 * K], radius=16 * K, fill=WHITE)     # fur brim
d.ellipse([156 * K, 40 * K, 186 * K, 70 * K], fill=WHITE)                              # pompom
hat = hat.rotate(14, resample=Image.BICUBIC, expand=True)
f = icon * 0.66 / hat.width                       # about two thirds of the icon wide
hat = hat.resize((round(hat.width * f), round(hat.height * f)), Image.LANCZOS)
shadow = Image.new("RGBA", hat.size, (0, 0, 0, 0))
shadow.putalpha(hat.getchannel("A").point(lambda a: a * 0.45))
shadow = shadow.filter(ImageFilter.GaussianBlur(4))
x, y = int(icon * 0.04), PAD + iy - int(hat.height * 0.80)      # the brim sits on the top edge
out.alpha_composite(shadow, (x + 3, max(0, y + 5)))
out.alpha_composite(hat, (x, max(0, y)))
out = out.crop(out.getbbox())
h = 96                                           # GDM shows the logo about 48 px high (sharp on 2x screens)
out.resize((round(out.width * h / out.height), h), Image.LANCZOS).save(sys.argv[2], optimize=True)
print(sys.argv[2])
