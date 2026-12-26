"""The Japanese addresses of the game functions runtime/modern_menu.c calls: mm_addresses.py [USA address...]

The two symbol lists (config/arm9, config/regions/YQUJ/arm9) name the same functions in the same order, so a
function's twin is the one at its place in the other list. One of another length is marked: read both before calling
it (0x0202d7a0, a save file unpacked: the same steps, the Japanese one with 16 bytes more).
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
WANTED = """0202edf8 02008fa4 0202a834 0202a700 0202b478 0202b508 0202b4c0 0202b550 0202b5e8 0202c278 0202c3bc 0202c454
0203f3ac 0202c95c 020445f0 0202e778 0202e788 02023cf4 02023d9c 0202c8d8 0202cca0 0202d76c 0202da74 0202d7a0 0202db28
020455cc 02045608 020451ac 020451f4 02045490 02045354""".split()


def functions(path):
    found = []
    for line in open(path, encoding="utf-8"):
        m = re.match(r"\S+ kind:function\((\w+),size=0x([0-9a-f]+).*? addr:0x([0-9a-f]+)", line)
        if m:
            found.append((int(m[3], 16), int(m[2], 16), m[1]))
    return sorted(found)


def main(wanted):
    usa = functions(ROOT / "config/arm9/symbols.txt")
    japan = functions(ROOT / "config/regions/YQUJ/arm9/symbols.txt")
    if len(usa) != len(japan):
        sys.exit(f"{len(usa)} functions against {len(japan)}")
    twin = {u[0]: (u, j) for u, j in zip(usa, japan)}
    for a in wanted:
        u, j = twin.get(int(a, 16), (None, None))
        if not u:
            sys.exit(f"no function at 0x{a}")
        other = "" if u[1:] == j[1:] else f" /* lengths differ: 0x{u[1]:x}, 0x{j[1]:x} */"
        print(f"GAME_ADDR(0x{u[0]:08x}u, 0x{j[0]:08x}u){other}")


main(sys.argv[1:] or WANTED)
