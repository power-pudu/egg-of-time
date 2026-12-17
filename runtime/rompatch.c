/* ROM patch decoders for translation mods (runtime/translation.c): IPS, BPS (byuu's format) and xdelta 1. BPS and
 * xdelta 1 are checked before they are applied: BPS carries CRC-32s of its source, its result and itself, xdelta 1 the
 * MD5s of its sources and result, so a patch meant for another ROM is refused instead of corrupting it. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "inflate.h"
#include "rompatch.h"

static int fail(char *err, size_t err_size, const char *msg) {
    snprintf(err, err_size, "%s", msg);
    return 0;
}

static uint32_t crc32(const uint8_t *p, size_t n) {
    uint32_t crc = 0xFFFFFFFFu;
    while (n--) {
        crc ^= *p++;
        for (int i = 0; i < 8; i++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1)));
    }
    return ~crc;
}

static uint32_t be16(const uint8_t *p) { return (uint32_t)p[0] << 8 | p[1]; }
static uint32_t be24(const uint8_t *p) { return (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2]; }
static uint32_t le32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

RomPatchFormat rompatch_format(const uint8_t *data, size_t size) {
    if (size >= 5 && !memcmp(data, "PATCH", 5)) return ROM_PATCH_IPS;
    if (size >= 4 && !memcmp(data, "BPS1", 4)) return ROM_PATCH_BPS;
    if (size >= 4 && data[0] == 0xD6 && data[1] == 0xC3 && data[2] == 0xC4 && data[3] == 0) return ROM_PATCH_XDELTA;
    if (size >= 4 && !memcmp(data, "%XD", 3)) return ROM_PATCH_XDELTA1; /* %XDZ004% and older xdelta 1 versions */
    return ROM_PATCH_UNKNOWN;
}

/* ---- IPS ---- */

/* Grows buf to hold at least need bytes, zeroing the new space: an IPS record can reach past the ROM's end. */
static int grow(uint8_t **buf, size_t *cap, size_t need, char *err, size_t err_size) {
    if (need <= *cap) return 1;
    size_t ncap = *cap ? *cap : 256;
    while (ncap < need) {
        if (ncap > SIZE_MAX / 2) {
            ncap = need;
            break;
        }
        ncap *= 2;
    }
    uint8_t *p = realloc(*buf, ncap);
    if (!p) return fail(err, err_size, "out of memory");
    memset(p + *cap, 0, ncap - *cap);
    *buf = p, *cap = ncap;
    return 1;
}

static int apply_ips(const uint8_t *patch, size_t n, const uint8_t *src, size_t src_size, uint8_t **out,
                     size_t *out_size, char *err, size_t err_size) {
    size_t cap = src_size ? src_size : 1, size = src_size, pos = 5;
    uint8_t *buf = malloc(cap);
    if (!buf) return fail(err, err_size, "out of memory");
    if (src_size) memcpy(buf, src, src_size);
    for (;;) {
        if (pos + 3 > n) goto bad;
        uint32_t off = be24(patch + pos);
        pos += 3;
        if (off == 0x454F46) break; /* "EOF" */
        if (pos + 2 > n) goto bad;
        size_t len = be16(patch + pos);
        pos += 2;
        if (len == 0) { /* run-length record: length, then the byte */
            if (pos + 3 > n) goto bad;
            len = be16(patch + pos);
            pos += 2;
            uint8_t value = patch[pos++];
            if (!grow(&buf, &cap, (size_t)off + len, err, err_size)) goto oom;
            memset(buf + off, value, len);
        } else { /* literal record */
            if (len > n - pos) goto bad;
            if (!grow(&buf, &cap, (size_t)off + len, err, err_size)) goto oom;
            memcpy(buf + off, patch + pos, len);
            pos += len;
        }
        if ((size_t)off + len > size) size = (size_t)off + len;
    }
    *out = buf;
    *out_size = size;
    return 1;
bad:
    free(buf);
    return fail(err, err_size, "malformed IPS patch");
oom:
    free(buf);
    return 0;
}

/* ---- BPS ---- */

/* BPS integers are bijective base-128, little endian, the last byte marked with bit 7. */
static int bps_varint(const uint8_t *p, size_t n, size_t *pos, uint64_t *value) {
    uint64_t v = 0, shift = 1;
    for (int groups = 0;; groups++) {
        if (*pos >= n || groups == 10) return 0;
        uint8_t b = p[(*pos)++];
        v += (uint64_t)(b & 0x7F) * shift;
        if (b & 0x80) break;
        shift <<= 7;
        v += shift;
    }
    *value = v;
    return 1;
}

static int apply_bps(const uint8_t *patch, size_t n, const uint8_t *src, size_t src_size, uint8_t **out,
                     size_t *out_size, char *err, size_t err_size) {
    if (n < 16) return fail(err, err_size, "malformed BPS patch");
    size_t pos = 4;
    uint64_t stated_src, target_size, metadata;
    if (!bps_varint(patch, n, &pos, &stated_src) || !bps_varint(patch, n, &pos, &target_size) ||
        !bps_varint(patch, n, &pos, &metadata))
        return fail(err, err_size, "malformed BPS patch");
    if (stated_src != src_size) return fail(err, err_size, "BPS patch is for another ROM");
    if (metadata > n - pos) return fail(err, err_size, "malformed BPS patch");
    pos += (size_t)metadata;
    if (target_size > SIZE_MAX || n - pos < 12) return fail(err, err_size, "malformed BPS patch");
    size_t size = (size_t)target_size, at = 0, src_rel = 0, tgt_rel = 0;
    uint8_t *dst = malloc(size ? size : 1);
    if (!dst) return fail(err, err_size, "out of memory");
    while (n - pos > 12) { /* the last 12 bytes are the three CRC-32s */
        uint64_t action;
        if (!bps_varint(patch, n - 12, &pos, &action)) goto bad;
        size_t len = (size_t)(action >> 2) + 1;
        switch (action & 3) {
        case 0: { /* source read: length bytes at an absolute source offset */
            uint64_t offset;
            if (!bps_varint(patch, n - 12, &pos, &offset)) goto bad;
            if (offset > src_size || len > src_size - (size_t)offset || len > size - at) goto bad;
            memcpy(dst + at, src + (size_t)offset, len);
            at += len;
            break;
        }
        case 1: /* target read: length literal bytes from the patch */
            if (len > n - 12 - pos || len > size - at) goto bad;
            memcpy(dst + at, patch + pos, len);
            pos += len;
            at += len;
            break;
        case 2: { /* source copy: relative to the last source position */
            uint64_t data;
            if (!bps_varint(patch, n - 12, &pos, &data)) goto bad;
            int64_t rel = (int64_t)(data >> 1);
            if (data & 1) rel = -rel;
            int64_t next = (int64_t)src_rel + rel;
            if (next < 0 || (uint64_t)next > src_size || len > src_size - (size_t)next || len > size - at) goto bad;
            src_rel = (size_t)next;
            memcpy(dst + at, src + src_rel, len);
            src_rel += len;
            at += len;
            break;
        }
        case 3: { /* target copy: relative to the last target position; may overlap, like a run */
            uint64_t data;
            if (!bps_varint(patch, n - 12, &pos, &data)) goto bad;
            int64_t rel = (int64_t)(data >> 1);
            if (data & 1) rel = -rel;
            int64_t next = (int64_t)tgt_rel + rel;
            if (next < 0 || (uint64_t)next >= at || len > size - at) goto bad;
            size_t from = (size_t)next;
            for (size_t i = 0; i < len; i++) dst[at + i] = dst[from + i];
            at += len;
            tgt_rel = from + len;
            break;
        }
        }
    }
    if (at != size || n - pos != 12) goto bad;
    if (crc32(patch, n - 4) != le32(patch + n - 4)) {
        free(dst);
        return fail(err, err_size, "BPS patch checksum mismatch");
    }
    if (crc32(src, src_size) != le32(patch + n - 12)) {
        free(dst);
        return fail(err, err_size, "BPS patch is for another ROM (source checksum mismatch)");
    }
    if (crc32(dst, size) != le32(patch + n - 8)) {
        free(dst);
        return fail(err, err_size, "BPS patch result checksum mismatch");
    }
    *out = dst;
    *out_size = size;
    return 1;
bad:
    free(dst);
    return fail(err, err_size, "malformed BPS patch");
}

/* MD5 (RFC 1321), which xdelta 1 patches give for their sources and result. */
static void md5(const uint8_t *p, size_t n, uint8_t digest[16]) {
    static const uint8_t r[64] = {7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
                                  5, 9,  14, 20, 5, 9,  14, 20, 5, 9,  14, 20, 5, 9,  14, 20,
                                  4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
                                  6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21};
    static uint32_t k[64];
    if (!k[0]) /* floor(abs(sin(i + 1)) * 2^32), exact in a double */
        for (int i = 0; i < 64; i++) k[i] = (uint32_t)(fabs(sin(i + 1.0)) * 4294967296.0);
    uint32_t h[4] = {0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u};
    uint64_t bits = (uint64_t)n * 8;
    for (size_t at = 0, last = (n + 8) / 64 * 64; at <= last; at += 64) {
        uint8_t block[64];
        if (at + 64 <= n) {
            memcpy(block, p + at, 64);
        } else { /* the tail, 0x80, zeros, and the length in bits */
            memset(block, 0, 64);
            if (at < n) memcpy(block, p + at, n - at);
            if (at <= n) block[n - at] = 0x80;
            if (at == last)
                for (int i = 0; i < 8; i++) block[56 + i] = (uint8_t)(bits >> 8 * i);
        }
        uint32_t w[16], a = h[0], b = h[1], c = h[2], d = h[3];
        for (int i = 0; i < 16; i++) w[i] = le32(block + 4 * i);
        for (int i = 0; i < 64; i++) {
            uint32_t f;
            int g;
            if (i < 16) f = (b & c) | (~b & d), g = i;
            else if (i < 32) f = (d & b) | (~d & c), g = (5 * i + 1) & 15;
            else if (i < 48) f = b ^ c ^ d, g = (3 * i + 5) & 15;
            else f = c ^ (b | ~d), g = (7 * i) & 15;
            uint32_t t = d;
            d = c, c = b;
            uint32_t x = a + f + k[i] + w[g];
            b += x << r[i] | x >> (32 - r[i]);
            a = t;
        }
        h[0] += a, h[1] += b, h[2] += c, h[3] += d;
    }
    for (int i = 0; i < 16; i++) digest[i] = (uint8_t)(h[i / 4] >> 8 * (i % 4));
}

/* xdelta 1.1 (%XDZ004%, often named .delta). Layout: a 32-byte header (magic, flags, name lengths), the two file
 * names, the patch's data segments, the control (XdeltaControl, serialized by EDSIO), the control's offset (4 bytes,
 * big-endian) and the magic again. With XD1_COMPRESSED each segment and the control are gzip members. The control
 * lists the sources (data segments of the patch, and the file it was made from, with its MD5) and the instructions:
 * copy length bytes at offset of source index, or, from a sequential source, its next length bytes (the offset is
 * then 0). EDSIO numbers are little-endian base-128 varints. */
#define XD1_COMPRESSED 8
#define XD1_CONTROL 0x8003
#define XD1_MAX_SOURCES 64
#define XD1_MIN(a, b) ((a) < (b) ? (a) : (b))

typedef struct Xd1Reader {
    const uint8_t *p;
    size_t n, pos;
    int bad;
} Xd1Reader;

static const uint8_t *xd1_take(Xd1Reader *c, size_t n) {
    if (c->bad || n > c->n - c->pos) {
        c->bad = 1;
        return NULL;
    }
    c->pos += n;
    return c->p + c->pos - n;
}

static uint64_t xd1_uint(Xd1Reader *c) {
    uint64_t value = 0;
    for (int shift = 0; shift < 64; shift += 7) {
        const uint8_t *b = xd1_take(c, 1);
        if (!b) return 0;
        value |= (uint64_t)(*b & 0x7F) << shift;
        if (!(*b & 0x80)) return value;
    }
    c->bad = 1;
    return 0;
}

/* The segment at *pos (want bytes when known, else 0): a gzip member when compressed, else want raw bytes (the rest
 * up to end when 0). Malloc'd, with *pos moved past it; NULL when damaged. */
static uint8_t *xd1_segment(const uint8_t *patch, size_t end, size_t *pos, int compressed, size_t want,
                            size_t *len) {
    if (*pos > end) return NULL;
    if (!compressed) {
        size_t n = want ? want : end - *pos;
        if (n > end - *pos) return NULL;
        uint8_t *out = malloc(n ? n : 1);
        if (out) memcpy(out, patch + *pos, n), *pos += n, *len = n;
        return out;
    }
    for (size_t cap = want ? want : 1 << 16; cap <= (size_t)1 << 28; cap *= 2) {
        uint8_t *out = malloc(cap ? cap : 1);
        if (!out) return NULL;
        size_t used = 0;
        long got = rt_gunzip(patch + *pos, end - *pos, out, cap, &used);
        if (got >= 0) {
            *pos += used, *len = (size_t)got;
            return out;
        }
        free(out);
        if (want) break; /* the length is known: the data is damaged */
    }
    return NULL;
}

static int apply_xdelta1(const uint8_t *patch, size_t n, const uint8_t *src, size_t src_size, uint8_t **out,
                         size_t *out_size, char *err, size_t err_size) {
    static const char magic[] = "%XDZ004%";
    if (n < 44 || memcmp(patch, magic, 8) || memcmp(patch + n - 8, magic, 8))
        return fail(err, err_size, n >= 4 && !memcmp(patch, magic, 4) ? "not an xdelta 1.1 patch (%XDZ004%)"
                                                                        : "not an xdelta 1 patch");
    uint32_t flags = be16(patch + 8) << 16 | be16(patch + 10), names = be16(patch + 12) << 16 | be16(patch + 14);
    int compressed = (flags & XD1_COMPRESSED) != 0;
    size_t end = n - 12, pos = 32 + (names >> 16) + (names & 0xFFFF);
    size_t control_at = be16(patch + n - 12) << 16 | be16(patch + n - 10), control_len = 0;
    uint8_t *control = xd1_segment(patch, end, &control_at, compressed, 0, &control_len);
    if (!control) return fail(err, err_size, "malformed xdelta 1 patch (control)");

    const char *why = "malformed xdelta 1 patch";
    char other[300] = ""; /* set when the source is not the one the patch was made from */
    const uint8_t *blob[XD1_MAX_SOURCES];
    uint8_t *owned[XD1_MAX_SOURCES] = {0};
    size_t blob_len[XD1_MAX_SOURCES], read[XD1_MAX_SOURCES] = {0};
    int sequential[XD1_MAX_SOURCES], count = 0;
    uint8_t *dst = NULL;
    Xd1Reader c = {control, control_len, 0, 0};
    const uint8_t *type = xd1_take(&c, 4);
    if (!type || be16(type) << 16 != 0 || be16(type + 2) != XD1_CONTROL) {
        why = "unknown xdelta 1 control record";
        goto bad;
    }
    xd1_take(&c, 4);
    const uint8_t *to_md5 = xd1_take(&c, 16);
    uint64_t to_len = xd1_uint(&c);
    xd1_take(&c, 1); /* has_data */
    uint64_t sources = xd1_uint(&c);
    if (c.bad || sources > XD1_MAX_SOURCES || to_len > (uint64_t)1 << 31) goto bad;
    /* Another dump of the same game can differ in bytes the patch never reads (a 2009 patch made from a scene dump
     * applies to the No-Intro one): a source that does not match is used anyway, and only the result decides. */
    for (; count < (int)sources; count++) {
        uint64_t name_len = xd1_uint(&c);
        const uint8_t *name = xd1_take(&c, (size_t)XD1_MIN(name_len, (uint64_t)control_len));
        const uint8_t *want_md5 = xd1_take(&c, 16);
        uint64_t length = xd1_uint(&c);
        const uint8_t *is_data = xd1_take(&c, 1), *seq = xd1_take(&c, 1);
        if (c.bad || length > (uint64_t)1 << 31) goto bad;
        sequential[count] = *seq != 0;
        uint8_t digest[16];
        if (*is_data) {
            size_t len = 0;
            owned[count] = xd1_segment(patch, end, &pos, compressed, (size_t)length, &len);
            if (owned[count]) md5(owned[count], len, digest);
            if (!owned[count] || len != length || memcmp(digest, want_md5, 16)) {
                why = "damaged xdelta 1 patch data";
                goto bad;
            }
            blob[count] = owned[count], blob_len[count] = len;
        } else {
            md5(src, src_size, digest);
            if (src_size != length || memcmp(digest, want_md5, 16)) {
                int at = snprintf(other, sizeof other, "the patch was made for another ROM (%.*s, %llu bytes, MD5 ",
                                  (int)XD1_MIN(name_len, 100), (const char *)name, (unsigned long long)length);
                for (int i = 0; i < 16; i++) at += snprintf(other + at, sizeof other - at, "%02x", want_md5[i]);
                at += snprintf(other + at, sizeof other - at, "); this one is %llu bytes, MD5 ",
                               (unsigned long long)src_size);
                for (int i = 0; i < 16; i++) at += snprintf(other + at, sizeof other - at, "%02x", digest[i]);
            }
            blob[count] = src, blob_len[count] = src_size;
        }
    }

    size_t size = (size_t)to_len, at = 0;
    dst = malloc(size ? size : 1);
    if (!dst) {
        why = "out of memory";
        goto bad;
    }
    for (uint64_t i = 0, insts = xd1_uint(&c); i < insts; i++) {
        uint64_t index = xd1_uint(&c), offset = xd1_uint(&c), length = xd1_uint(&c);
        if (c.bad) goto bad;
        if (index < (uint64_t)count && sequential[index]) offset = read[index], read[index] += (size_t)length;
        if (index >= (uint64_t)count || offset > blob_len[index] || length > blob_len[index] - offset ||
            length > size - at) {
            why = other[0] ? other : "xdelta 1 instruction out of range";
            goto bad;
        }
        memcpy(dst + at, blob[index] + offset, (size_t)length);
        at += (size_t)length;
    }
    uint8_t digest[16];
    md5(dst, at, digest);
    if (at != size || memcmp(digest, to_md5, 16)) {
        why = other[0] ? other : "the patched ROM does not match the xdelta 1 patch's checksum";
        goto bad;
    }
    for (int i = 0; i < count; i++) free(owned[i]);
    free(control);
    *out = dst;
    *out_size = size;
    return 1;
bad:
    for (int i = 0; i < count + 1 && i < XD1_MAX_SOURCES; i++) free(owned[i]);
    free(control);
    free(dst);
    return fail(err, err_size, why);
}

int rompatch_apply(RomPatchFormat format, const uint8_t *patch, size_t patch_size, const uint8_t *src,
                   size_t src_size, uint8_t **out, size_t *out_size, char *err, size_t err_size) {
    switch (format) {
    case ROM_PATCH_IPS: return apply_ips(patch, patch_size, src, src_size, out, out_size, err, err_size);
    case ROM_PATCH_BPS: return apply_bps(patch, patch_size, src, src_size, out, out_size, err, err_size);
    case ROM_PATCH_XDELTA1: return apply_xdelta1(patch, patch_size, src, src_size, out, out_size, err, err_size);
    default: return fail(err, err_size, "not an IPS, BPS or xdelta 1 patch");
    }
}
