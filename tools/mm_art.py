"""Our own pictures of the modern menus as C data: runtime/mm_art.inc.

    python tools/mm_art.py KEYS_FOLDER

Outlines: how much of each pixel of the game's seven character illustrations (menu/Extra/illust) is the character and
  not the white paper around, 0 to 15, run-length coded: rows of the 132 x 191 pixels from CUT of each. KEYS_FOLDER has them as
  key0.png to key6.png, 256 x 192 pictures whose transparency is the outline (nothing else of them is used)."""
import sys

CUT = (62, 1)  # where the illustrations have anything (as body_image)


def outline(path):
    from PIL import Image
    a = Image.open(path).convert("RGBA").getchannel("A").load()
    v = [(a[x, y] * 15 + 127) // 255 for y in range(CUT[1], CUT[1] + 191) for x in range(CUT[0], CUT[0] + 132)]
    out, i = [], 0
    while i < len(v):  # a byte a run: how many - 1 above, the value below
        n = 1
        while n < 16 and i + n < len(v) and v[i + n] == v[i]:
            n += 1
        out.append((n - 1) << 4 | v[i])
        i += n
    return out


def main():
    o = ["/* Made by tools/mm_art.py: do not edit. */\n"]
    total = 0
    for i in range(7):
        r = outline(f"{sys.argv[1]}/key{i}.png")
        total += len(r)
        lines = [",".join(map(str, r[k:k + 40])) for k in range(0, len(r), 40)]
        o.append(f"static const uint8_t outline_{i}[] = {{\n" + ",\n".join(lines) + "};\n")
    open("runtime/mm_art.inc", "w", encoding="utf-8", newline="\n").write("".join(o))
    print("outlines", total, "bytes")


main()
