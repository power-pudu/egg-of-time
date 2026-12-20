"""Dump every location's era and area name, the game's own per-location table, from the ROMs.

The table: overlay 12, 0x29D entries of two bytes at file offset 0x374B8 (USA): the era (a string of
msg/big/menu.msg, 0xFF none) and the area (a string of msg/big/map.msg, 0xFF none), by location id. The Japanese
ROM has the same table; it is found there by the USA table's bytes.

Text files: "\0\0\0\0TEXT", u8 language slots, u24 strings, u32 ?, then u32 offsets (string-major, slot-minor).
A string is UTF-8 over glyph numbers of msg/big/msgcmn.fnt, ending in one end code. The font's ASCII table (u16 by
ASCII code at 0x0C) names most glyphs; the rest (accents, kana, kanji) were read off the fonts (FR_GLYPHS,
JA_GLYPHS) and checked against the save point names the game's Load screen shows (docs/saveLocations.ts).

The Steam release (optional fifth argument, its resources.bin) adds German, Spanish, Italian, Korean and both
Chineses from its own text, Localize/<lang>/msg/*.txt: map.txt's line n is map.msg's string n, the eras are menu.txt's
lines 42-47 (menu.msg's strings 0x27-0x2C), and <NAME_xxx> tags take the default names, player.txt's lines 0-7.

Usage: python tools/location_names.py <USA .nds> <JP .nds> <out .md> <out .ts> [Steam resources.bin]
"""
import struct
import sys
import zlib

LOCATIONS = 0x29D
USA_TABLE = 0x374B8


def u16(b, o): return struct.unpack_from('<H', b, o)[0]
def u32(b, o): return struct.unpack_from('<I', b, o)[0]


class Rom:
    def __init__(self, path):
        self.d = open(path, 'rb').read()
        d = self.d
        self.fnt, self.fat = u32(d, 0x40), u32(d, 0x48)
        self.ovt, self.ovt_size = u32(d, 0x50), u32(d, 0x54)
        self.paths = {}
        self._dir(0xF000, '')

    def _dir(self, did, prefix):
        d, base = self.d, self.fnt + 8 * (did & 0xFFF)
        p, fid = self.fnt + u32(self.d, base), u16(self.d, base + 4)
        while True:
            n = d[p]; p += 1
            if n == 0: break
            name = d[p:p + (n & 0x7F)].decode('latin1'); p += n & 0x7F
            if n & 0x80:
                self._dir(u16(d, p), prefix + name + '/'); p += 2
            else:
                self.paths[prefix + name] = fid; fid += 1

    def file_id(self, fid):
        a, b = u32(self.d, self.fat + 8 * fid), u32(self.d, self.fat + 8 * fid + 4)
        return self.d[a:b]

    def file(self, path): return self.file_id(self.paths[path])

    def overlay(self, n):
        e = self.ovt + 32 * n
        data, flags = self.file_id(u32(self.d, e + 24)), u32(self.d, e + 28)
        return blz(data) if flags & 0x01000000 else data


def blz(c):
    """Backwards LZ (the DS overlays' compression)."""
    end = len(c)
    hdr, extra = u32(c, end - 8), u32(c, end - 4)
    top, bottom = hdr & 0xFFFFFF, hdr >> 24
    out = bytearray(c) + bytearray(extra)
    src, dst, stop = end - bottom, end + extra, end - top
    while src > stop:
        flags = c[src - 1]; src -= 1
        for _ in range(8):
            if src <= stop: break
            if flags & 0x80:
                hi, lo = out[src - 1], out[src - 2]; src -= 2
                n, disp = (hi >> 4) + 3, ((hi & 0xF) << 8 | lo) + 3
                for _ in range(n):
                    out[dst - 1] = out[dst - 1 + disp]; dst -= 1
            else:
                out[dst - 1] = out[src - 1]; src -= 1; dst -= 1
            flags <<= 1
    return bytes(out)


class Msg:
    def __init__(self, b):
        assert b[:8] == b'\0\0\0\0TEXT'
        self.b, self.slots, self.count = b, b[8], b[9] | b[10] << 8 | b[11] << 16

    def codes(self, s, slot):
        b, i = self.b, s * self.slots + slot
        a = u32(b, 16 + 4 * i)
        e = u32(b, 20 + 4 * i) if i + 1 < self.slots * self.count else len(b)
        out, p = [], a
        while p < e:
            c = b[p]
            if c < 0x80 or c >= 0xF0: p += 1
            elif c < 0xE0: c = (c & 0x1F) << 6 | (b[p + 1] & 0x3F); p += 2
            else: c = (c & 0xF) << 12 | (b[p + 1] & 0x3F) << 6 | (b[p + 2] & 0x3F); p += 3
            if p >= e: break  # the end code
            out.append(c)
        return out


def ascii_map(fnt):
    m = {}
    for a in range(32, 127):
        g = u16(fnt, 12 + 2 * a)
        if g != 0xFFFF and g not in m: m[g] = chr(a)
    return m


# Glyphs read off the fonts (the Japanese font's kana and kanji; the USA font's accents).
JA_GLYPHS = {21: 'の', 24: 'い', 30: 'ー', 32: 'な', 36: 'た', 40: 'て', 42: 'か', 45: 'し', 46: 'に', 51: 'ン', 53: 'が', 54: 'こ', 58: 'れ', 59: 'ら', 63: 'ま', 64: 'ス', 66: 'も', 71: '？', 77: 'ッ', 79: 'お', 80: 'ル', 82: 'ト', 83: 'イ', 85: 'ラ', 87: 'よ', 89: 'り', 90: 'き', 91: 'さ', 94: 'ア', 101: 'け', 105: 'え', 108: 'シ', 109: 'ド', 111: 'リ', 113: 'マ', 114: 'ク', 117: 'み', 118: 'や', 123: 'ガ', 125: 'ジ', 126: 'デ', 129: 'レ', 130: '人', 131: 'プ', 132: 'サ', 133: 'ム', 134: 'ロ', 135: 'カ', 136: 'テ', 140: 'ネ', 143: 'ィ', 146: 'ナ', 147: 'オ', 148: '魔', 151: 'バ', 152: '大', 153: 'メ', 158: '１', 159: 'フ', 160: 'エ', 162: 'ボ', 163: '時', 168: '来', 169: '者', 170: 'ハ', 175: 'グ', 177: 'ノ', 179: 'ョ', 182: 'ャ', 183: 'ュ', 188: '中', 192: '城', 201: 'チ', 204: 'パ', 206: '技', 207: 'ビ', 212: 'ブ', 213: '場', 215: 'ツ', 216: '神', 219: '村', 222: '２', 224: '代', 225: '屋', 227: 'ゴ', 229: 'へ', 230: '黒', 231: 'ほ', 232: '世', 234: '山', 237: '火', 238: '竜', 239: 'げ', 241: 'ゲ', 248: 'ケ', 251: '殿', 252: 'ゆ', 253: '所', 262: '下', 265: '３', 266: '思', 267: '夢', 268: 'ポ', 272: '最', 274: '地', 278: '元', 279: '死', 284: 'ェ', 288: '天', 292: '年', 300: '水', 302: '家', 304: '道', 307: '底', 309: '光', 313: '原', 316: '森', 322: '恐', 324: 'ヘ', 325: '修', 329: '現', 332: '空', 333: '海', 335: '広', 343: '未', 345: '次', 348: '町', 351: '始', 353: '不', 355: '号', 360: '無', 362: '跡', 376: 'ぽ', 377: '自', 378: '虹', 379: '６', 380: '器', 381: '層', 382: '闘', 387: '化', 393: '古', 394: '窟', 400: '里', 404: '北', 405: '民', 407: '刑', 408: '鳥', 411: '橋', 415: '廃', 416: '墟', 418: '名', 422: '工', 427: '果', 435: '小', 438: '巨', 442: '太', 447: '残', 448: '洞', 457: '々', 466: '務', 469: '議', 470: 'ゼ', 478: '暗', 496: '院', 510: '砂', 522: '陽', 525: '闇', 545: '西', 549: '宮', 571: '巣', 579: '漠', 596: '裏', 627: '岩', 633: '究', 634: '活', 646: '平', 656: '万', 658: '氷', 684: '塔', 690: '研', 705: '緑', 740: '岬', 745: '視', 772: '監', 790: '遺', 898: '湿', 903: '樹', 950: '細', 1014: '滝', 1028: '雪', 1156: '渓', 1157: '谷'}
FR_GLYPHS = {25: 'é', 59: 'è', 64: 'ê', 74: 'â', 79: 'ô', 95: 'Â', 103: '°'}

NAME_CODE = 0x177  # + k: the name the player gave character k (Crono 0 .. Magus 6), and Epoch 7
PLAYER_NAMES = ['Crono', 'Marle', 'Lucca', 'Robo', 'Frog', 'Ayla', 'Magus', 'Epoch']
PLAYER_NAMES_JA = ['クロノ', 'マール', 'ルッカ', 'ロボ', 'カエル', 'エイラ', '魔王', 'シルバード']


NAME_CODE_JA = 0x5E6
# Eras whose menu.msg string is empty in a language (French: the Dimensional Vortex): map.msg has the name.
ERA_IN_MAP = {0x2C: 106}


STEAM_LANGS = ['de', 'es', 'it', 'ko', 'zh-Hans', 'zh-Hant']
ERA_FIRST, STEAM_ERA_LINE = 0x27, 42
STEAM_TAGS = ['CRO', 'MAR', 'LUC', 'ROB', 'FRO', 'AYL', 'MAG', 'EPO']


class SteamArchive:
    """resources.bin ("ARC1"): every block XORed with the LCG n = n * 0x41C64E6D + 12345 (byte n >> 24), n starting at
    0x19000000 + the block's offset; a block is a big-endian u32 length, then gzip. Header: "ARC1", u32, file list's
    offset, size. File list: u32 count, then (name's offset in the list, data offset, data size)."""

    def __init__(self, path):
        self.f = open(path, 'rb')
        h = self._read(0, 16)
        assert h[:4] == b'ARC1', 'not a Steam resources.bin'
        lst = self._block(*struct.unpack_from('<II', h, 8))
        self.files = {}
        for i in range(u32(lst, 0)):
            at, off, size = struct.unpack_from('<III', lst, 4 + 12 * i)
            self.files[lst[at:lst.index(b'\0', at)].decode()] = (off, size)

    def _read(self, off, size):
        self.f.seek(off)
        b, v = bytearray(self.f.read(size)), 0x19000000 + off
        for i in range(len(b)):
            v = (v * 0x41C64E6D + 12345) & 0xFFFFFFFF
            b[i] ^= v >> 24
        return bytes(b)

    def _block(self, off, size):
        b = self._read(off, size)
        return zlib.decompress(b[4:], 47)[:struct.unpack('>I', b[:4])[0]]

    def lines(self, lang, base):
        """The lines of Localize/<lang>/msg/<base>.txt, without the keys some files start each line with."""
        t = self._block(*self.files['Localize/%s/msg/%s.txt' % (lang, base)]).decode('utf-8-sig')
        out = []
        for line in t.split('\n'):
            line = line.rstrip('\r')
            key, comma, rest = line.partition(',')
            out.append(rest if comma and key.startswith(('MSG_', 'FLD_')) and key.replace('_', '').isalnum() else line)
        return out


def steam_names(arc):
    """For each Steam language: the era (menu.txt) and area (map.txt) by string number of menu.msg/map.msg."""
    out = {}
    for lang in STEAM_LANGS:
        player, menu, mp = arc.lines(lang, 'player'), arc.lines(lang, 'menu'), arc.lines(lang, 'map')

        def clean(s):
            for k, tag in enumerate(STEAM_TAGS):
                s = s.replace('<NAME_%s>' % tag, player[k])
            return ' '.join(s.replace('\\', ' ').split())
        out[lang] = ({e: clean(menu[STEAM_ERA_LINE + e - ERA_FIRST]) for e in range(ERA_FIRST, ERA_FIRST + 6)},
                     [clean(x) for x in mp])
    return out


def text(gmap, codes, ja=False):
    names, base = (PLAYER_NAMES_JA, NAME_CODE_JA) if ja else (PLAYER_NAMES, NAME_CODE)
    return ''.join(names[c - base] if base <= c < base + 8 else gmap.get(c, '{%d}' % c)
                   for c in codes)


def main(usa_path, jp_path, md_out, ts_out, steam_path=None):
    usa, jp = Rom(usa_path), Rom(jp_path)
    ov_u, ov_j = usa.overlay(12), jp.overlay(12)
    tab_u = ov_u[USA_TABLE:USA_TABLE + 2 * LOCATIONS]
    j = ov_j.find(tab_u[:64])
    assert j >= 0, 'Japanese table not found'
    tab_j = ov_j[j:j + 2 * LOCATIONS]

    result = {}
    for name, rom, tab, slots in (('usa', usa, tab_u, (1, 3)), ('jp', jp, tab_j, (0,))):
        fnt = rom.file('msg/big/msgcmn.fnt')
        menu, mp = Msg(rom.file('msg/big/menu.msg')), Msg(rom.file('msg/big/map.msg'))
        gmap = ascii_map(fnt)
        gmap.update(JA_GLYPHS if name == 'jp' else FR_GLYPHS)
        result[name] = (gmap, menu, mp, tab, slots)

    def names(lang, loc):
        key, si = {'en': ('usa', 0), 'fr': ('usa', 1), 'ja': ('jp', 0)}[lang]
        gmap, menu, mp, tab, slots = result[key]
        e, a = tab[2 * loc], tab[2 * loc + 1]
        ja = lang == 'ja'
        era = menu.codes(e, slots[si]) if e != 0xFF else []
        if e in ERA_IN_MAP and not era: era = mp.codes(ERA_IN_MAP[e], slots[si])
        return (text(gmap, era, ja),
                text(gmap, mp.codes(a, slots[si]), ja) if a != 0xFF else '')

    steam = steam_names(SteamArchive(steam_path)) if steam_path else {}
    langs = ['en', 'fr', 'ja'] + [l for l in STEAM_LANGS if l in steam]

    def steam_pair(lang, loc):
        eras, areas = steam[lang]
        e, a = tab_u[2 * loc], tab_u[2 * loc + 1]
        return eras.get(e, ''), areas[a] if a != 0xFF and a < len(areas) else ''

    rows = []
    for loc in range(LOCATIONS):
        rows.append((loc, tab_u[2 * loc], tab_u[2 * loc + 1],
                     [names(l, loc) if l in ('en', 'fr', 'ja') else steam_pair(l, loc) for l in langs]))

    unknown = sum(('{' in x) for r in rows for p in r[3] for x in p)
    title = {'en': '', 'fr': ' (FR)', 'ja': ' (JA)', 'de': ' (DE)', 'es': ' (ES)', 'it': ' (IT)', 'ko': ' (KO)',
             'zh-Hans': ' (ZH-Hans)', 'zh-Hant': ' (ZH-Hant)'}
    key = {'zh-Hans': 'zhHans', 'zh-Hant': 'zhHant'}
    with open(md_out, 'w', encoding='utf-8', newline='\n') as f:
        f.write('# Location names\n\n'
                'Every location id\'s era and area, from the game\'s own per-location table. Generated by\n'
                '`tools/location_names.py` from the USA ROM (English slot 1, French slot 3), the Japanese ROM\n'
                '(slot 0) and the Steam release\'s text (German, Spanish, Italian, Korean, Chinese).\n\n'
                '## The table\n\n'
                '- USA: overlay 12 (ov012.bin, decompressed, base 0x021216E0) file offset `0x374B8`, RAM `0x02158B98`.\n'
                '- 0x29D entries (location ids 0x000-0x29C), 2 bytes each: `u8 era`, `u8 area`; `0xFF` = none.\n'
                '- `era` is a string number of `msg/big/menu.msg`; `area` of `msg/big/map.msg`.\n'
                '- The same bytes are in the Japanese ROM\'s overlay 12.\n'
                '- Era 0x2C (Dimensional Vortex) is empty in menu.msg\'s French slot; its name is map.msg string 106.\n'
                '- Name codes in a string (USA 0x177 + k, Japan 0x5E6 + k) are the names the player gave: k = 0 Crono ..\n'
                '  6 Magus, 7 Epoch; shown here with the default names.\n'
                '- The live location id is the save slot\'s u16 at +0x428 (docs/save-points.md).\n'
                '- Steam languages (resources.bin, Localize/<lang>/msg/*.txt): map.txt\'s line n is map.msg\'s string n;\n'
                '  the eras are menu.txt\'s lines 42-47 (menu.msg 0x27-0x2C); `<NAME_CRO>`-style tags take the\n'
                '  language\'s default names (player.txt lines 0-7); `\\` is a line break.\n\n'
                '## Locations\n\n'
                '| Location | Era # | Area # | ' + ' | '.join('Era%s | Area%s' % (title[l], title[l]) for l in langs) + ' |\n'
                '|---|---|---|' + '---|---|' * len(langs) + '\n')
        for loc, e, a, pairs in rows:
            f.write('| 0x%03X | 0x%02X | 0x%02X | ' % (loc, e, a) + ' | '.join('%s | %s' % p for p in pairs) + ' |\n')
    with open(ts_out, 'w', encoding='utf-8', newline='\n') as f:
        f.write('// Every location id\'s era and area, the game\'s own names (USA ROM: en, fr; Japanese ROM: ja).\n'
                '// Generated by Egg of Time tools/location_names.py from the per-location table in overlay 12; de, es, it, ko,\n'
                '// zhHans and zhHant from the Steam release\'s text, with its default names.\n'
                '// Empty strings: the game shows no era or area there.\n\n'
                'export interface LocalizedName { ' + '; '.join('%s: string' % key.get(l, l) for l in langs) + ' }\n'
                'export interface LocationName { era: LocalizedName; area: LocalizedName }\n\n'
                'export const LOCATION_NAMES: readonly LocationName[] = [\n')
        q = lambda s: '"' + s.replace('\\', '\\\\').replace('"', '\\"') + '"'
        for loc, e, a, pairs in rows:
            part = lambda i: ', '.join('%s: %s' % (key.get(l, l), q(p[i])) for l, p in zip(langs, pairs))
            f.write('  /* 0x%03X */ { era: { %s }, area: { %s } },\n' % (loc, part(0), part(1)))
        f.write(']\n')
    print('rows', len(rows), 'names with unknown glyphs', unknown)


if __name__ == '__main__':
    main(*sys.argv[1:6])
