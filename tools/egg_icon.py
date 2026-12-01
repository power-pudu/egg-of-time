# Draws the Egg of Time launcher egg at high resolution: the desktop icon's egg (cream top, tan bottom, dark brown
# swirl marks, dark outline), redrawn smooth. Writes egg_1024.png (transparent). The Android launcher icon's
# foregrounds (android/res/mipmap-*/ic_launcher_foreground.png) are it at 64 dp centred on 108 dp: 108, 162, 216, 324
# and 432 pixels square, the egg 64, 96, 128, 192 and 256 (Lanczos).
import math
from PIL import Image, ImageDraw, ImageFilter

S = 1024
cx, cy = S / 2, S * 0.53
rx, top_ry, bot_ry = S * 0.29, S * 0.45, S * 0.37  # narrower, taller top: an egg


def egg_r(t):  # radius at angle t (0 right, pi/2 down)
    s = math.sin(t)
    ry = bot_ry if s > 0 else top_ry
    # flatten the sides toward the top a little
    k = 1.0 - 0.10 * max(0.0, -s)
    return rx * k, ry


pts = []
for i in range(720):
    t = 2 * math.pi * i / 720
    a, b = egg_r(t)
    pts.append((cx + a * math.cos(t), cy + b * math.sin(t)))

mask = Image.new('L', (S, S), 0)
ImageDraw.Draw(mask).polygon(pts, fill=255)

# shell: light cream at the upper left to tan at the bottom right, with a soft highlight
shell = Image.new('RGBA', (S, S))
px = shell.load()
for y in range(S):
    for x in range(S):
        u = (x - (cx - rx * 0.35)) / (rx * 2.2)
        v = (y - (cy - top_ry * 0.55)) / (top_ry + bot_ry)
        d = max(0.0, min(1.0, 0.75 * v + 0.35 * u + 0.05))
        c0, c1 = (238, 222, 194), (138, 92, 48)
        r = c0[0] + (c1[0] - c0[0]) * d
        g = c0[1] + (c1[1] - c0[1]) * d
        b = c0[2] + (c1[2] - c0[2]) * d
        h = math.exp(-(((x - (cx - rx * 0.30)) / (rx * 0.42)) ** 2 + ((y - (cy - top_ry * 0.55)) / (top_ry * 0.30)) ** 2))
        r, g, b = r + (255 - r) * 0.55 * h, g + (250 - g) * 0.55 * h, b + (240 - b) * 0.55 * h
        px[x, y] = (int(r), int(g), int(b), 255)

# the swirl marks: dark brown flowing strokes across the shell
marks = Image.new('RGBA', (S, S), (0, 0, 0, 0))
dm = ImageDraw.Draw(marks)
brown = (58, 34, 18, 255)


def stroke(f, t0, t1, w0, w1, n=200):
    prev = None
    for i in range(n + 1):
        t = t0 + (t1 - t0) * i / n
        x, y = f(t)
        w = w0 + (w1 - w0) * math.sin(math.pi * i / n)
        dm.ellipse((x - w, y - w, x + w, y + w), fill=brown)


# upper curls (as the small ones at the top of the desktop egg)
stroke(lambda t: (cx - rx * 0.50 + t * rx * 0.45, cy - top_ry * 0.66 + math.sin(t * 7) * S * 0.03), 0, 1, 3, 8)
stroke(lambda t: (cx - rx * 0.02 + t * rx * 0.40, cy - top_ry * 0.70 + math.sin(t * 6 + 1) * S * 0.035), 0, 1, 3, 8)
# curling marks running down the shell (C and S shapes)
def curl(x0, y0, h, amp, ph, w):
    stroke(lambda t: (x0 + math.sin(t * math.pi * 1.6 + ph) * amp, y0 + t * h), 0, 1, 3, w)
curl(cx - rx * 0.55, cy - top_ry * 0.25, bot_ry * 1.05, rx * 0.16, 0.0, 13)
curl(cx - rx * 0.05, cy - top_ry * 0.40, bot_ry * 1.15, rx * 0.20, 2.0, 15)
curl(cx + rx * 0.50, cy - top_ry * 0.20, bot_ry * 0.95, rx * 0.15, 4.0, 12)
stroke(lambda t: (cx - rx * 0.80 + t * rx * 1.6, cy + bot_ry * 0.62 + math.sin(t * 5 + 1) * S * 0.03), 0, 1, 3, 10)
marks = marks.filter(ImageFilter.GaussianBlur(1.2))

egg = Image.alpha_composite(shell, marks)
out = Image.new('RGBA', (S, S), (0, 0, 0, 0))
out.paste(egg, (0, 0), mask)
# dark outline
ol = Image.new('RGBA', (S, S), (0, 0, 0, 0))
ImageDraw.Draw(ol).line(pts + [pts[0]], fill=(40, 24, 12, 255), width=14, joint='curve')
out = Image.alpha_composite(out, ol)
out.save('egg_1024.png')
print('ok')
