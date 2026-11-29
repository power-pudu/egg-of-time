/* The game's ARM9 code from the ROM (rom_extract.h).
 *
 * The header gives the ARM9 program (offset 0x20, entry 0x24, address 0x28, size 0x2C), the file allocation table
 * (0x48) and the ARM9 overlay table (0x50, 0x54). The program's build information sits right before its two
 * "nitrocode" words (0xDEC00621, 0x2106C0DE): the autoload list (start, end), the autoload data's address, the BSS
 * range, and where its compressed part ends (0: not compressed). That part is compressed backwards from its end
 * (BLZ); dsd's extraction clears the field once decompressed, and so does this. The program proper ends where the
 * autoload data starts; that data holds each autoload block (ITCM, DTCM) in the list's order, each entry its
 * address, size and BSS size.
 *
 * DS Protect 1.05 keeps parts of the program encrypted until they run. Each range follows a 7-word stub whose words
 * 0-2 and 4-5 are fixed and whose last word is the range's key, repeated as the word that ends the range. Its words
 * are decrypted with a variant of RC4: key bytes from the seed, a key schedule that walks the state backwards, and
 * per word the first two bytes XORed with the key stream, the third with 1, the fourth kept. This follows ds-rom's
 * crypto/dsprot.rs (MIT licence, by AetiasHax, after taxicat1's work on DS Protect).
 *
 * Each overlay's table entry: id, address, size, BSS size, static initialisers, file id, and the compressed size
 * with flags in its top byte (bit 0: BLZ-compressed). */
#include <SDL3/SDL.h>

#include "rom_extract.h"

static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8), p[2] = (uint8_t)(v >> 16), p[3] = (uint8_t)(v >> 24); }

static int fail(char *err, size_t n, const char *why) {
    SDL_snprintf(err, n, "%s", why);
    return 0;
}

/* BLZ: in[0..size) compressed from its end; out has size + the footer's extra bytes. NULL when malformed. */
static uint8_t *blz_decompress(const uint8_t *in, uint32_t size, uint32_t *out_size) {
    if (size < 8) return NULL;
    uint32_t info = rd32(in + size - 8), extra = rd32(in + size - 4);
    uint32_t header = in[size - 5], comp = info & 0xFFFFFF;
    if (comp > size || header > comp || header < 8) return NULL;
    uint32_t total = size + extra;
    uint8_t *out = SDL_malloc(total ? total : 1);
    if (!out) return NULL;
    memcpy(out, in, size);
    uint32_t src = size - header, dst = total, stop = size - comp;
    while (src > stop) {
        uint8_t flags = in[--src];
        for (int i = 0; i < 8 && src > stop; i++, flags <<= 1) {
            if (flags & 0x80) {
                if (src < stop + 2) goto bad;
                src -= 2;
                uint32_t v = in[src] | in[src + 1] << 8, n = (v >> 12) + 3, disp = (v & 0xFFF) + 3;
                for (uint32_t k = 0; k < n; k++) {
                    if (dst == 0 || dst - 1 + disp >= total) goto bad;
                    dst--;
                    out[dst] = out[dst + disp];
                }
            } else {
                if (dst == 0) goto bad;
                out[--dst] = in[--src];
            }
        }
    }
    *out_size = total;
    return out;
bad:
    SDL_free(out);
    return NULL;
}

/* DS Protect's RC4 variant. */
typedef struct Rc4 { uint8_t s[256]; uint8_t i, j; } Rc4;

static void rc4_init(Rc4 *r, const uint8_t key[16]) {
    for (int k = 0; k < 256; k++) r->s[k] = (uint8_t)k;
    unsigned j = 0;
    for (int k = 0; k < 256; k++) {
        int i = 255 - k;
        j = (j + r->s[i] + key[k % 16]) & 0xFF;
        uint8_t t = r->s[j];
        r->s[j] = r->s[i], r->s[i] = t;
    }
    r->i = r->j = 0;
}

static uint8_t rc4_next(Rc4 *r) {
    r->i++;
    r->j += r->s[r->i];
    uint8_t t = r->s[r->i];
    r->s[r->i] = r->s[r->j], r->s[r->j] = t;
    return r->s[(uint8_t)(r->s[r->i] + r->s[r->j])];
}

static const uint32_t DSPROT_105[6] = {0xbafe0f18, 0xe59caf7a, 0xe2861884, 0xe1c5da54, 0xea018a6b, 0xeb0070c2};
static const uint32_t DSPROT_RANGE_105[5] = {0xe92d0001, 0xe3a0000c, 0xe080000f, 0xe8bd0001, 0xea000000};

/* Decrypts module m's DS Protect 1.05 ranges, if it has DS Protect. 0 if a range is malformed. */
static int dsprot_decrypt(RomModule *m, char *err, size_t n) {
    uint32_t words = m->size / 4;
    int found = 0;
    for (uint32_t w = 0; w + 6 <= words && !found; w++) {
        int k = 0;
        while (k < 6 && rd32(m->data + 4 * (w + k)) == DSPROT_105[k]) k++;
        found = k == 6;
    }
    if (!found) return 1;
    for (uint32_t w = 0; w + 7 <= words; w++) {
        const uint8_t *p = m->data + 4 * w;
        if (rd32(p) != DSPROT_RANGE_105[0] || rd32(p + 4) != DSPROT_RANGE_105[1] || rd32(p + 8) != DSPROT_RANGE_105[2] ||
            rd32(p + 16) != DSPROT_RANGE_105[3] || rd32(p + 20) != DSPROT_RANGE_105[4])
            continue;
        uint32_t seed = rd32(p + 24);
        if ((seed & 0xFF000000) != 0xEB000000) return fail(err, n, "DS Protect: an unexpected key");
        uint8_t b[4] = {(uint8_t)seed, (uint8_t)(seed >> 8), (uint8_t)(seed >> 16), (uint8_t)(seed >> 24)}, key[16];
        for (int k = 0; k < 16; k++) key[k] = b[k % 4];
        key[0] ^= 0xFF, key[15] ^= 0xFF;
        Rc4 r;
        rc4_init(&r, key);
        uint32_t v = w + 7;
        for (; v < words && rd32(m->data + 4 * v) != seed; v++) {
            uint8_t *q = m->data + 4 * v;
            q[0] ^= rc4_next(&r);
            q[1] ^= rc4_next(&r);
            q[2] ^= 0x01;
        }
        if (v == words) return fail(err, n, "DS Protect: a range without its end");
        w = v;
    }
    return 1;
}

static RomModule *add(RomImage *img, const char *name, uint32_t base, uint8_t *data, uint32_t size, int overlay_id) {
    RomModule *mods = SDL_realloc(img->modules, (size_t)(img->count + 1) * sizeof *mods);
    if (!mods) return NULL;
    img->modules = mods;
    RomModule *m = &mods[img->count++];
    SDL_snprintf(m->name, sizeof m->name, "%s", name);
    m->base = base, m->data = data, m->size = size, m->overlay_id = overlay_id;
    return m;
}

static uint8_t *copy(const uint8_t *p, uint32_t n) {
    uint8_t *c = SDL_malloc(n ? n : 1);
    if (c) memcpy(c, p, n);
    return c;
}

static int extract(const uint8_t *rom, size_t size, RomImage *img, char *err, size_t n) {
    if (size < 0x200) return fail(err, n, "not a DS ROM (too small)");
    uint32_t off = rd32(rom + 0x20), ram = rd32(rom + 0x28), len = rd32(rom + 0x2C);
    img->entry = rd32(rom + 0x24);
    if (off > size || len > size - off || len < 0x1000) return fail(err, n, "the ARM9 program is outside the ROM");
    const uint8_t *code = rom + off;
    uint32_t info = 0;
    for (uint32_t o = 0; o + 0x24 <= 0x1000 && !info; o += 4)
        if (rd32(code + o + 0x1C) == 0xDEC00621 && rd32(code + o + 0x20) == 0x2106C0DE) info = o + 1;
    if (!info--) return fail(err, n, "the ARM9 program has no build information");
    uint32_t list0 = rd32(code + info), list1 = rd32(code + info + 4), data0 = rd32(code + info + 8);
    uint32_t comp_end = rd32(code + info + 0x14);
    uint8_t *arm9;
    uint32_t arm9_size;
    if (comp_end) {
        if (comp_end < ram || comp_end - ram > len) return fail(err, n, "the ARM9 program's compressed part is malformed");
        uint32_t comp = comp_end - ram, dec_size;
        uint8_t *dec = blz_decompress(code, comp, &dec_size);
        if (!dec) return fail(err, n, "the ARM9 program does not decompress");
        arm9_size = dec_size + (len - comp);
        arm9 = SDL_realloc(dec, arm9_size);
        if (!arm9) return SDL_free(dec), fail(err, n, "out of memory");
        memcpy(arm9 + dec_size, code + comp, len - comp);
        wr32(arm9 + info + 0x14, 0);
    } else {
        arm9 = copy(code, len), arm9_size = len;
    }
    if (!arm9) return fail(err, n, "out of memory");
    if (list0 < ram || list1 < list0 || list1 - ram > arm9_size || data0 < ram || data0 - ram > arm9_size ||
        (list1 - list0) % 12) {
        SDL_free(arm9);
        return fail(err, n, "the ARM9 program's autoload list is malformed");
    }
    RomModule *main_mod = add(img, "main", ram, arm9, data0 - ram, -1);
    if (!main_mod) return SDL_free(arm9), fail(err, n, "out of memory");
    uint32_t at = data0 - ram;
    for (uint32_t e = list0 - ram, k = 0; e < list1 - ram; e += 12, k++) {
        uint32_t base = rd32(arm9 + e), sz = rd32(arm9 + e + 4);
        if (sz > arm9_size - at) return fail(err, n, "an autoload block is outside the ARM9 program");
        uint8_t *c = copy(arm9 + at, sz);
        if (!c || !add(img, k == 0 ? "itcm" : k == 1 ? "dtcm" : "autoload", base, c, sz, -1)) return fail(err, n, "out of memory");
        at += sz;
    }
    if (!dsprot_decrypt(&img->modules[0], err, n)) return 0;

    uint32_t fat = rd32(rom + 0x48), fat_size = rd32(rom + 0x4C), ovt = rd32(rom + 0x50), ovt_size = rd32(rom + 0x54);
    if (ovt > size || ovt_size > size - ovt || fat > size || fat_size > size - fat)
        return fail(err, n, "the overlay table is outside the ROM");
    for (uint32_t e = 0; e + 32 <= ovt_size; e += 32) {
        const uint8_t *t = rom + ovt + e;
        uint32_t id = rd32(t), base = rd32(t + 4), file = rd32(t + 24), packed = rd32(t + 28);
        if ((uint64_t)file * 8 + 8 > fat_size) return fail(err, n, "an overlay's file is missing");
        uint32_t start = rd32(rom + fat + 8 * file), end = rd32(rom + fat + 8 * file + 4);
        if (end < start || end > size) return fail(err, n, "an overlay's file is outside the ROM");
        uint8_t *data;
        uint32_t sz;
        if (packed >> 24 & 1) {
            data = blz_decompress(rom + start, end - start, &sz);
            if (!data) return fail(err, n, "an overlay does not decompress");
        } else {
            data = copy(rom + start, end - start), sz = end - start;
            if (!data) return fail(err, n, "out of memory");
        }
        char name[8];
        SDL_snprintf(name, sizeof name, "ov%03u", (unsigned)id);
        if (!add(img, name, base, data, sz, (int)id)) return SDL_free(data), fail(err, n, "out of memory");
    }
    return 1;
}

int rom_extract(const uint8_t *rom, size_t size, RomImage *out, char *err, size_t err_size) {
    SDL_zerop(out);
    if (extract(rom, size, out, err, err_size)) return 1;
    rom_image_free(out);
    return 0;
}

void rom_image_free(RomImage *img) {
    for (int i = 0; i < img->count; i++) SDL_free(img->modules[i].data);
    SDL_free(img->modules);
    SDL_zerop(img);
}
