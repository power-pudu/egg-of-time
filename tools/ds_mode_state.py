"""Copies a save state with the game's Game Mode set to DS (battles with the bottom screen's touch menu), for tests.

    python tools/ds_mode_state.py <in.state> <out.state>

The state's main RAM is its 4 MB block (the first block 0x400000 bytes long, after the header); the save
configuration's address is at 0x020708d0, and Game Mode is bit 7 of its byte 2 (1 = Classic). A battle keeps the
interface it started with: use a state saved before the battle. Never write over the player's own states."""
import struct
import sys

RAM_SIZE = 0x400000
CONFIG_PTR = 0x708D0


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    src, dst = sys.argv[1], sys.argv[2]
    data = bytearray(open(src, "rb").read())
    at = data.find(struct.pack("<I", RAM_SIZE))
    if at < 0:
        sys.exit("no main RAM block in " + src)
    ram = at + 4
    ptr = struct.unpack_from("<I", data, ram + CONFIG_PTR)[0]
    if ptr >> 24 != 0x02:
        sys.exit("no save configuration (0x%08x)" % ptr)
    mode = ram + (ptr - 0x02000000) + 2
    print("Game Mode was %s" % ("Classic" if data[mode] & 0x80 else "DS"))
    data[mode] &= 0x7F
    open(dst, "wb").write(data)


if __name__ == "__main__":
    main()
