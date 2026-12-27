"""Our own pictures of the modern menus as C data: runtime/mm_art.inc.

    python tools/mm_art.py KEYS_FOLDER

- Shapes: the clock's hands, SVG paths flattened to polygons.
- Outlines: how much of each pixel of the game's seven character illustrations (menu/Extra/illust) is the character and
  not the white paper around, 0 to 15, run-length coded: rows of the 128 x 172 cut out of each. KEYS_FOLDER has them as
  key0.png to key6.png, 256 x 192 pictures whose transparency is the outline (nothing else of them is used)."""
import math
import re
import sys

# the cut out of each illustration: the face's column, which is its middle, and its first row, 128 x 172 (as body_image)
CUT = [(120, 0), (126, 6), (130, 1), (121, 20), (127, 16), (122, 4), (93, 1)]


def flatten(d, steps=6):
    """The path's closed contours as lists of points."""
    tok = re.findall(r"[a-zA-Z]|-?(?:\d+\.?\d*|\.\d+)", d)
    out, i, x, y, cmd = [], 0, 0.0, 0.0, ""
    px = py = None  # the last curve's second control point

    def num():
        nonlocal i
        i += 1
        return float(tok[i - 1])

    while i < len(tok):
        if tok[i].isalpha():
            cmd = tok[i]
            i += 1
        c, rel = cmd.lower(), cmd.islower()
        bx, by = (x, y) if rel else (0, 0)
        if c == "z":
            x, y = out[-1][0]
            continue
        if c == "m":
            x, y = bx + num(), by + num()
            out.append([(x, y)])
            cmd = "l" if rel else "L"
        elif c == "l":
            x, y = bx + num(), by + num()
            out[-1].append((x, y))
        elif c == "h":
            x = bx + num()
            out[-1].append((x, y))
        elif c == "v":
            y = by + num()
            out[-1].append((x, y))
        elif c in "cs":
            if c == "s":
                x1, y1 = (2 * x - px, 2 * y - py) if px is not None else (x, y)
            else:
                x1, y1 = bx + num(), by + num()
            x2, y2 = bx + num(), by + num()
            x3, y3 = bx + num(), by + num()
            for k in range(1, steps + 1):
                t = k / steps
                u = 1 - t
                out[-1].append((u ** 3 * x + 3 * u * u * t * x1 + 3 * u * t * t * x2 + t ** 3 * x3,
                                u ** 3 * y + 3 * u * u * t * y1 + 3 * u * t * t * y2 + t ** 3 * y3))
            px, py = x2, y2
            x, y = x3, y3
            continue
        px = py = None
    return out


def circle(cx, cy, r, n=20):
    return [(cx + r * math.cos(2 * math.pi * k / n), cy + r * math.sin(2 * math.pi * k / n)) for k in range(n)]


def hand(l, w):
    """A hand of length l pointing up from (0, 0): its parts, outer ones first, then the dark ones inside."""
    b, s = l * .52, l * .86
    f = lambda p: flatten(" ".join(p) if not isinstance(p, str) else p)
    outer = [f(f"M{-w} 0L{-w * .35} {-b}h{w * .7}L{w} 0Z"), f(f"M{-w * .3} 0V{l * .2}h{w * .6}V0Z"), [circle(0, l * .27, w * 1.15)],
             f(f"M0 {-b - w * .4}C{-w * 2.6} {-b - w * 1.6} {-w * .9} {-l * .74} {-w * .3} {-s}L{-w * .2} {-l}h{w * .4}L{w * .3} {-s}"
               f"C{w * .9} {-l * .74} {w * 2.6} {-b - w * 1.6} 0 {-b - w * .4}Z"), [circle(0, -b, w * .75)]]
    inner = [f(f"M{-w * .5} {-w * 1.6}L0 {-b * .86}L{w * .5} {-w * 1.6}Z"),
             f(f"M0 {-b - w * 1.5}C{-w * 1.5} {-b - w * 2.1} {-w * .4} {-l * .74} 0 {-s}C{w * .4} {-l * .74} {w * 1.5} {-b - w * 2.1} 0 {-b - w * 1.5}Z"),
             [circle(0, l * .27, w * .5)]]
    return outer, inner


def emit(name, contours, scale):
    v = []
    for c in contours:
        v += [str(len(c))] + [f"{round(x * scale)},{round(y * scale)}" for x, y in c]
    return f"static const int16_t {name}[] = {{{','.join(v)},0}};\n"


def outline(path, cut):
    from PIL import Image
    a = Image.open(path).convert("RGBA").getchannel("A").load()
    v = [(a[x, y] * 15 + 127) // 255 for y in range(cut[1], cut[1] + 172) for x in range(cut[0] - 64, cut[0] + 64)]
    out, i = [], 0
    while i < len(v):  # a byte a run: how many - 1 above, the value below
        n = 1
        while n < 16 and i + n < len(v) and v[i + n] == v[i]:
            n += 1
        out.append((n - 1) << 4 | v[i])
        i += n
    return out


def main():
    o = ["/* Made by tools/mm_art.py: do not edit. Shapes: a contour's point count, then its points in 1/100 units; 0 ends one. */\n"]
    for name, l, w in (("hour", 150, 20), ("minute", 214, 18)):
        for part, shapes in zip(("outer", "inner"), hand(l, w)):
            for i, s in enumerate(shapes):
                o.append(emit(f"hand_{name}_{part}{i}", s, 100))
    total = 0
    for i, cut in enumerate(CUT):
        r = outline(f"{sys.argv[1]}/key{i}.png", cut)
        total += len(r)
        lines = [",".join(map(str, r[k:k + 40])) for k in range(0, len(r), 40)]
        o.append(f"static const uint8_t outline_{i}[] = {{\n" + ",\n".join(lines) + "};\n")
    open("runtime/mm_art.inc", "w", encoding="utf-8", newline="\n").write("".join(o))
    print("outlines", total, "bytes")


main()
