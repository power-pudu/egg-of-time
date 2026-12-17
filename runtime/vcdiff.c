/* Applies an xdelta3 (VCDIFF, RFC 3284) patch to a Nintendo DS ROM that xdelta3 refuses.
 *
 * Many translation patches were not made from a clean dump but from the dump unpacked and repacked by ndstool, as the
 * patchers they came with do before applying them (ndstool -x, then ndstool -c). The repacked ROM holds the same files
 * laid out differently, so the patch's window checksums fail on the dump itself. The patch is applied to the dump,
 * and when that fails, to the dump rebuilt the way that ndstool lays a ROM out:
 *
 * - the header's first 0x200 bytes, zeros up to 0x4000, then the ARM9 program (its size from the header);
 * - the ARM9 overlay table (4-byte aligned), the ARM7 program and the banner (0x200-aligned each), the file name table
 *   (4-byte aligned) rebuilt from the folders, then the file allocation table;
 * - the files right after the table, 4-byte aligned and zero-padded: the overlays first, then each folder's files
 *   followed by its subfolders. ndstool reads the folders back from the disk, so names come in Windows' order
 *   (compared upper-cased), not the ROM's, and the files get new IDs in that order;
 * - the ROM ends 4-byte aligned.
 *
 * A dump whose secure area is decrypted (the first ARM9 bytes read E7FFDEFF) cannot rebuild the secure area of a dump
 * that kept it encrypted, and the header of such a dump carries that area's CRC: the checksum of the patch window
 * holding the header and secure area then fails while every other one matches. That window copies those bytes from
 * the source unchanged, so its mismatch is accepted in that case alone, and the note says so.
 *
 * Only the default code table and uncompressed sections are supported (what xdelta3 writes with -S none or for
 * already-compressed data); other patches need xdelta3 itself. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "vcdiff.h"

#define SECURE_AREA_END 0x8000
#define DECRYPTED_SECURE_AREA 0xE7FFDEFFu
#define MAX_OUTPUT ((size_t)1 << 30)

static int fail(char *err, size_t err_size, const char *msg) {
    snprintf(err, err_size, "%s", msg);
    return 0;
}

/* RFC 3284 section 5.6, the default code table: two (type, size, mode) halves per code; type 0 none, 1 ADD, 2 RUN,
 * 3 COPY. */
typedef struct Half {
    uint8_t type, size, mode;
} Half;

static Half code_table[256][2];

static void build_code_table(void) {
    if (code_table[0][0].type) return;
    int k = 0;
#define PUT(t1, s1, m1, t2, s2, m2) \
    (code_table[k][0] = (Half){t1, s1, m1}, code_table[k][1] = (Half){t2, s2, m2}, k++)
    PUT(2, 0, 0, 0, 0, 0);
    PUT(1, 0, 0, 0, 0, 0);
    for (int s = 1; s < 18; s++) PUT(1, s, 0, 0, 0, 0);
    for (int m = 0; m < 9; m++) {
        PUT(3, 0, m, 0, 0, 0);
        for (int s = 4; s < 19; s++) PUT(3, s, m, 0, 0, 0);
    }
    for (int m = 0; m < 6; m++)
        for (int a = 1; a < 5; a++)
            for (int c = 4; c < 7; c++) PUT(1, a, 0, 3, c, m);
    for (int m = 6; m < 9; m++)
        for (int a = 1; a < 5; a++) PUT(1, a, 0, 3, 4, m);
    for (int m = 0; m < 9; m++) PUT(3, 4, m, 1, 1, 0);
#undef PUT
}

typedef struct Cursor {
    const uint8_t *p;
    size_t n, pos;
    int bad;
} Cursor;

static int byte_at(Cursor *c) {
    if (c->pos >= c->n) {
        c->bad = 1;
        return 0;
    }
    return c->p[c->pos++];
}

/* A VCDIFF integer: big-endian base-128. */
static size_t integer(Cursor *c) {
    uint64_t v = 0;
    for (int i = 0; i < 10; i++) {
        int x = byte_at(c);
        if (c->bad) return 0;
        v = v << 7 | (x & 0x7F);
        if (v > MAX_OUTPUT * 2) break;
        if (!(x & 0x80)) return (size_t)v;
    }
    c->bad = 1;
    return 0;
}

static uint32_t adler32(const uint8_t *p, size_t n) {
    uint32_t a = 1, b = 0;
    while (n) {
        size_t chunk = n < 5552 ? n : 5552;
        n -= chunk;
        while (chunk--) a += *p++, b += a;
        a %= 65521, b %= 65521;
    }
    return b << 16 | a;
}

/* Decodes the patch against source into *out (malloc'd); the windows whose checksum failed are counted in *bad, and
 * *bad_late tells whether one starts at or past the secure area. 0 with a message when it cannot be decoded. */
static int decode(const uint8_t *patch, size_t n, const uint8_t *source, size_t source_size, uint8_t **out,
                  size_t *out_size, int *bad, int *bad_late, char *err, size_t err_size) {
    if (n < 5 || patch[0] != 0xD6 || patch[1] != 0xC3 || patch[2] != 0xC4 || patch[3] != 0)
        return fail(err, err_size, "not an xdelta3 (VCDIFF) patch");
    if (patch[4] & 3)
        return fail(err, err_size,
                    "the patch uses secondary compression or its own code table; xdelta3 is needed for it");
    build_code_table();
    Cursor c = {patch, n, 5, 0};
    if (patch[4] & 4) c.pos += integer(&c); /* application header */
    uint8_t *dst = NULL;
    size_t size = 0;
    const char *why = "the patch is damaged";
    *bad = *bad_late = 0;
    while (!c.bad && c.pos < n) {
        int wi = byte_at(&c);
        size_t seg_len = 0, seg_pos = 0;
        if (wi & 3) seg_len = integer(&c), seg_pos = integer(&c);
        integer(&c); /* length of the delta encoding */
        size_t target_len = integer(&c);
        if (byte_at(&c)) {
            why = "the patch compresses its sections; xdelta3 is needed for it";
            goto bad;
        }
        size_t data_len = integer(&c), inst_len = integer(&c), addr_len = integer(&c);
        uint32_t checksum = 0;
        if (wi & 4)
            for (int i = 0; i < 4; i++) checksum = checksum << 8 | (uint32_t)byte_at(&c);
        if (c.bad || data_len > n - c.pos || inst_len > n - c.pos - data_len ||
            addr_len > n - c.pos - data_len - inst_len || target_len > MAX_OUTPUT - size)
            goto bad;
        Cursor data = {patch + c.pos, data_len, 0, 0}, inst = {data.p + data_len, inst_len, 0, 0},
               addr = {inst.p + inst_len, addr_len, 0, 0};
        c.pos += data_len + inst_len + addr_len;
        if (wi & 1 ? seg_pos > source_size || seg_len > source_size - seg_pos
                   : seg_pos > size || seg_len > size - seg_pos) {
            why = "the patch reads past the end of the ROM: it was made for another ROM";
            goto bad;
        }
        uint8_t *grown = realloc(dst, size + target_len + 1);
        if (!grown) {
            why = "out of memory";
            goto bad;
        }
        dst = grown;
        const uint8_t *seg = (wi & 1 ? source : dst) + seg_pos;
        uint8_t *tgt = dst + size;
        size_t at = 0, near[4] = {0}, same[768] = {0};
        int next_near = 0;
        while (!inst.bad && inst.pos < inst.n) {
            const Half *code = code_table[byte_at(&inst)];
            for (int h = 0; h < 2; h++) {
                if (!code[h].type) continue;
                size_t len = code[h].size ? code[h].size : integer(&inst);
                if (inst.bad || len > target_len - at) goto bad;
                if (code[h].type == 1) {
                    if (len > data.n - data.pos) goto bad;
                    memcpy(tgt + at, data.p + data.pos, len);
                    data.pos += len;
                } else if (code[h].type == 2) {
                    memset(tgt + at, byte_at(&data), len);
                    if (data.bad) goto bad;
                } else {
                    size_t here = seg_len + at, x, mode = code[h].mode;
                    if (mode == 0) x = integer(&addr);
                    else if (mode == 1) x = here - integer(&addr);
                    else if (mode < 6) x = near[mode - 2] + integer(&addr);
                    else x = same[(mode - 6) * 256 + (size_t)byte_at(&addr)];
                    if (addr.bad || x >= here) goto bad;
                    near[next_near] = x;
                    next_near = (next_near + 1) % 4;
                    same[x % 768] = x;
                    for (size_t k = x; k < x + len; k++) /* may overlap what it writes */
                        tgt[at + k - x] = k < seg_len ? seg[k] : tgt[k - seg_len];
                }
                at += len;
            }
        }
        if (inst.bad || at != target_len) {
            why = "the patch is damaged (a window decodes to the wrong size)";
            goto bad;
        }
        if ((wi & 4) && adler32(tgt, at) != checksum) {
            ++*bad;
            if (size >= SECURE_AREA_END) *bad_late = 1;
        }
        size += at;
    }
    if (c.bad) goto bad;
    *out = dst ? dst : malloc(1);
    *out_size = size;
    return *out != NULL;
bad:
    free(dst);
    return fail(err, err_size, why);
}

static uint32_t u32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static uint16_t u16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static void put32(uint8_t *p, uint32_t v) {
    for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> 8 * i);
}
static void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8); }

/* A folder as ndstool reads it back from the disk: its entries in Windows' order. */
typedef struct Entry {
    const uint8_t *name;
    int len;
    int dir; /* index in Tree.dirs for a folder, else -1 */
    int file; /* the file's old ID */
    int order; /* the ROM's order, for equal names */
} Entry;

typedef struct Dir {
    Entry *entries;
    int count;
} Dir;

typedef struct Tree {
    const uint8_t *rom;
    size_t size;
    uint32_t fnt;
    Dir *dirs; /* in depth-first order of the sorted folders: their new IDs */
    int count, cap, bad;
} Tree;

static int compare_entries(const void *a, const void *b) {
    const Entry *x = a, *y = b;
    for (int i = 0; i < x->len && i < y->len; i++) {
        int cx = x->name[i], cy = y->name[i];
        if (cx >= 'a' && cx <= 'z') cx -= 32;
        if (cy >= 'a' && cy <= 'z') cy -= 32;
        if (cx != cy) return cx - cy;
    }
    return x->len != y->len ? x->len - y->len : x->order - y->order;
}

/* Reads folder dir_id and its subfolders; returns its index in tree->dirs, numbered as ndstool does: each folder,
 * then its subfolders in order. */
static int walk(Tree *t, unsigned dir_id, int depth) {
    size_t at = t->fnt + 8 * (size_t)(dir_id & 0xFFF);
    if (depth > 64 || at + 8 > t->size || t->count >= 4096) return t->bad = 1, -1;
    size_t o = t->fnt + u32(t->rom + at);
    int file_id = u16(t->rom + at + 4);
    Dir d = {0};
    int cap = 0;
    while (!t->bad && o < t->size && t->rom[o]) {
        int type = t->rom[o], len = type & 0x7F;
        if (o + 1 + len + (type & 0x80 ? 2 : 0) > t->size) return t->bad = 1, -1;
        if (d.count == cap) {
            cap = cap ? cap * 2 : 16;
            Entry *e = realloc(d.entries, (size_t)cap * sizeof *e);
            if (!e) return free(d.entries), t->bad = 1, -1;
            d.entries = e;
        }
        Entry *e = &d.entries[d.count];
        *e = (Entry){t->rom + o + 1, len, -1, -1, d.count};
        o += 1 + (size_t)len;
        if (type & 0x80) {
            e->dir = u16(t->rom + o); /* the old folder ID, replaced by its index below */
            o += 2;
        } else {
            e->file = file_id++;
        }
        d.count++;
    }
    if (o >= t->size) t->bad = 1;
    if (t->bad) return free(d.entries), -1;
    if (d.count) qsort(d.entries, (size_t)d.count, sizeof *d.entries, compare_entries);
    if (t->count == t->cap) {
        int dcap = t->cap ? t->cap * 2 : 16;
        Dir *dirs = realloc(t->dirs, (size_t)dcap * sizeof *dirs);
        if (!dirs) return free(d.entries), t->bad = 1, -1;
        t->dirs = dirs, t->cap = dcap;
    }
    int index = t->count++;
    t->dirs[index] = d;
    for (int i = 0; i < d.count; i++) {
        int old = t->dirs[index].entries[i].dir;
        if (old < 0) continue;
        int sub = walk(t, (unsigned)old, depth + 1);
        if (sub < 0) return -1;
        t->dirs[index].entries[i].dir = sub;
    }
    return index;
}

typedef struct Buf {
    uint8_t *p;
    size_t n, cap;
    int bad;
} Buf;

static void put(Buf *b, const void *data, size_t n) {
    if (b->bad) return;
    if (n > MAX_OUTPUT - b->n) {
        b->bad = 1;
        return;
    }
    if (b->n + n > b->cap) {
        size_t cap = b->cap ? b->cap : 1 << 16;
        while (cap < b->n + n) cap *= 2;
        uint8_t *p = realloc(b->p, cap);
        if (!p) {
            b->bad = 1;
            return;
        }
        b->p = p, b->cap = cap;
    }
    if (data) memcpy(b->p + b->n, data, n);
    else memset(b->p + b->n, 0, n);
    b->n += n;
}

static void align(Buf *b, size_t a) { put(b, NULL, (a - b->n % a) % a); }

/* Writes folder index's file name table entries (the main table's entry, its names), then its subfolders'; order gets
 * the old IDs of its files in their new order. */
static void add_dir(const Tree *t, int index, int parent, Buf *main_table, Buf *sub, int *order, int *count,
                    int max) {
    const Dir *d = &t->dirs[index];
    uint8_t *m = main_table->p + 8 * (size_t)index;
    put32(m, (uint32_t)(main_table->n + sub->n));
    put16(m + 4, (uint16_t)*count);
    put16(m + 6, (uint16_t)parent);
    for (int i = 0; i < d->count; i++) {
        const Entry *e = &d->entries[i];
        uint8_t type = (uint8_t)(e->len | (e->dir >= 0 ? 0x80 : 0));
        put(sub, &type, 1);
        put(sub, e->name, (size_t)e->len);
        if (e->dir >= 0) {
            uint8_t id[2];
            put16(id, (uint16_t)(0xF000 + e->dir));
            put(sub, id, 2);
        } else if (*count < max) {
            order[(*count)++] = e->file;
        } else {
            sub->bad = 1;
        }
    }
    put(sub, NULL, 1);
    for (int i = 0; i < d->count; i++)
        if (d->entries[i].dir >= 0)
            add_dir(t, d->entries[i].dir, 0xF000 + index, main_table, sub, order, count, max);
}

static int in_rom(size_t size, uint64_t at, uint64_t n) { return at <= size && n <= size - at; }

/* The ROM laid out as ndstool -c lays out what ndstool -x extracted from it (see the top of the file); NULL when its
 * tables do not allow it. */
static uint8_t *rebuild(const uint8_t *rom, size_t size, size_t *out_size) {
    if (size < 0x200) return NULL;
    uint32_t fnt = u32(rom + 0x40), fat = u32(rom + 0x48), count = u32(rom + 0x4C) / 8;
    if (!in_rom(size, fat, (uint64_t)count * 8) || count > 0xF000 || fnt >= size) return NULL;
    Tree t = {rom, size, fnt, NULL, 0, 0, 0};
    int *order = malloc((count ? count : 1) * sizeof *order);
    Buf main_table = {0}, sub = {0}, out = {0};
    int ok = 0, placed = 0;
    if (!order || walk(&t, 0xF000, 0) != 0 || t.bad) goto done;

    /* The overlays keep their IDs: they come first. */
    uint8_t *seen = calloc(count ? count : 1, 1);
    if (!seen) goto done;
    for (int table = 0x50; table <= 0x58; table += 8) {
        uint32_t at = u32(rom + table), n = u32(rom + table + 4) / 32;
        if (!in_rom(size, at, (uint64_t)n * 32)) placed = -1;
        for (uint32_t k = 0; placed >= 0 && k < n; k++) {
            uint32_t id = u32(rom + at + 32 * k + 24);
            if (id >= count || seen[id]) placed = -1;
            else seen[id] = 1, order[placed++] = (int)id;
        }
    }
    for (int i = 0; placed >= 0 && i < placed; i++)
        if (!seen[i]) placed = -1; /* the overlays are not the first files */
    free(seen);
    if (placed < 0) goto done;

    put(&main_table, NULL, 8 * (size_t)t.count);
    if (main_table.bad) goto done;
    int files = placed;
    add_dir(&t, 0, t.count, &main_table, &sub, order, &files, (int)count);
    if (sub.bad || files != (int)count) goto done; /* the file name table does not name every file */

    uint32_t arm9 = u32(rom + 0x20), arm9_size = u32(rom + 0x2C), ov9 = u32(rom + 0x50), ov9_size = u32(rom + 0x54);
    uint32_t arm7 = u32(rom + 0x30), arm7_size = u32(rom + 0x3C), banner = u32(rom + 0x68);
    if (!in_rom(size, arm9, arm9_size) || !in_rom(size, ov9, ov9_size) || !in_rom(size, arm7, arm7_size) ||
        !in_rom(size, banner, 0x840))
        goto done;
    put(&out, rom, 0x200);
    put(&out, NULL, 0x3E00);
    put(&out, rom + arm9, arm9_size);
    align(&out, 4);
    size_t ov9_at = out.n;
    put(&out, rom + ov9, ov9_size);
    align(&out, 0x200);
    size_t arm7_at = out.n;
    put(&out, rom + arm7, arm7_size);
    align(&out, 0x200);
    size_t banner_at = out.n;
    put(&out, rom + banner, 0x840);
    align(&out, 4);
    size_t fnt_at = out.n;
    put(&out, main_table.p, main_table.n);
    put(&out, sub.p, sub.n);
    align(&out, 4);
    size_t fat_at = out.n;
    put(&out, NULL, 8 * (size_t)count);
    for (uint32_t id = 0; id < count && !out.bad; id++) {
        align(&out, 4);
        uint32_t a = u32(rom + fat + 8 * (size_t)order[id]), b = u32(rom + fat + 8 * (size_t)order[id] + 4);
        if (b < a || !in_rom(size, a, b - a)) goto done;
        size_t here = out.n;
        put(&out, rom + a, b - a);
        if (out.bad) break;
        put32(out.p + fat_at + 8 * (size_t)id, (uint32_t)here);
        put32(out.p + fat_at + 8 * (size_t)id + 4, (uint32_t)(here + b - a));
    }
    align(&out, 4);
    if (out.bad || out.n > 0xFFFFFFFFu) goto done;
    put32(out.p + 0x30, (uint32_t)arm7_at);
    put32(out.p + 0x40, (uint32_t)fnt_at);
    put32(out.p + 0x44, (uint32_t)(main_table.n + sub.n));
    put32(out.p + 0x48, (uint32_t)fat_at);
    put32(out.p + 0x50, (uint32_t)ov9_at);
    put32(out.p + 0x68, (uint32_t)banner_at);
    put32(out.p + 0x80, (uint32_t)out.n);
    uint32_t crc = 0xFFFF;
    for (int i = 0; i < 0x15E; i++) {
        crc ^= out.p[i];
        for (int k = 0; k < 8; k++) crc = crc & 1 ? crc >> 1 ^ 0xA001 : crc >> 1;
    }
    put16(out.p + 0x15E, (uint16_t)crc);
    ok = 1;
done:
    for (int i = 0; i < t.count; i++) free(t.dirs[i].entries);
    free(t.dirs);
    free(order);
    free(main_table.p);
    free(sub.p);
    if (!ok) {
        free(out.p);
        return NULL;
    }
    *out_size = out.n;
    return out.p;
}

int vcdiff_apply_rom(const uint8_t *patch, size_t patch_size, const uint8_t *rom, size_t rom_size, uint8_t **out,
                     size_t *out_size, char *note, size_t note_size, char *err, size_t err_size) {
    int bad, bad_late;
    note[0] = 0;
    if (!decode(patch, patch_size, rom, rom_size, out, out_size, &bad, &bad_late, err, err_size)) return 0;
    if (!bad) return 1;
    free(*out);
    *out = NULL;
    size_t rebuilt_size = 0;
    uint8_t *rebuilt = rebuild(rom, rom_size, &rebuilt_size);
    if (rebuilt) {
        int ok = decode(patch, patch_size, rebuilt, rebuilt_size, out, out_size, &bad, &bad_late, err, err_size);
        free(rebuilt);
        if (!ok) return 0;
        int n = snprintf(note, note_size,
                         "the patch was made from the ROM repacked by ndstool: applied to the ROM rebuilt that way");
        if (!bad) return 1;
        int decrypted = rom_size >= 0x4004 && u32(rom + 0x4000) == DECRYPTED_SECURE_AREA;
        if (decrypted && !bad_late) {
            if (n > 0 && (size_t)n < note_size)
                snprintf(note + n, note_size - (size_t)n,
                         "\nthe checksum of the patch's first window (header and secure area, copied as they are) "
                         "differs: your dump has the secure area decrypted, the one the patch was made from probably "
                         "not");
            return 1;
        }
        free(*out);
        *out = NULL;
        note[0] = 0;
    }
    snprintf(err, err_size, "the patch was made for another ROM: %d of its checksums do not match", bad);
    return 0;
}
