/* The recompiler's project model (recomp_project.h), as tools/recomp's dsdconfig.py, extracode.py and recomp.py's
 * load_overrides build it. Where Python keeps a dict, the order is its insertion order, and a key seen again
 * keeps its first place with the last value: the generated files depend on that order. */
#include <SDL3/SDL.h>
#include <string.h>

#include "recomp_project.h"

#define EXTRA_OVERLAY_ID_BASE 1000 /* extracode.py: extra modules count as overlays (checked resident) */

static int fail(char *err, size_t n, const char *fmt, const char *arg) {
    SDL_snprintf(err, n, fmt, arg);
    return 0;
}

/* ---- the address map ---- */

static uint32_t map_slot(const RcMap *m, uint32_t key) {
    uint32_t i = (key * 0x9E3779B1u) & (m->cap - 1);
    while (m->vals[i] >= 0 && m->keys[i] != key) i = (i + 1) & (m->cap - 1);
    return i;
}

int rc_map_get(const RcMap *m, uint32_t key) {
    if (!m->cap) return -1;
    uint32_t i = map_slot(m, key);
    return m->vals[i] >= 0 ? m->vals[i] : -1;
}

int rc_map_put(RcMap *m, uint32_t key, int val) {
    if ((uint32_t)(m->count + 1) * 2 > m->cap) { /* load at most a half */
        RcMap g = {0};
        g.cap = m->cap ? m->cap * 2 : 64;
        g.keys = SDL_malloc(g.cap * sizeof *g.keys);
        g.vals = SDL_malloc(g.cap * sizeof *g.vals);
        if (!g.keys || !g.vals) return SDL_free(g.keys), SDL_free(g.vals), 0;
        for (uint32_t i = 0; i < g.cap; i++) g.vals[i] = -1;
        for (uint32_t i = 0; i < m->cap; i++)
            if (m->vals[i] >= 0) {
                uint32_t s = map_slot(&g, m->keys[i]);
                g.keys[s] = m->keys[i], g.vals[s] = m->vals[i];
            }
        g.count = m->count;
        SDL_free(m->keys), SDL_free(m->vals);
        *m = g;
    }
    uint32_t s = map_slot(m, key);
    if (m->vals[s] < 0) m->count++;
    m->keys[s] = key, m->vals[s] = val;
    return 1;
}

void rc_map_free(RcMap *m) {
    SDL_free(m->keys), SDL_free(m->vals);
    SDL_zerop(m);
}

/* ---- modules ---- */

int rc_contains(const RcModule *m, int64_t addr) { return addr >= m->base && addr < (int64_t)m->base + m->size; }

static uint32_t read_le(const RcModule *m, uint32_t addr, int n) { /* int.from_bytes(data[o:o+n]): short at the end */
    uint32_t o = addr - m->base, v = 0;
    for (int k = 0; k < n && o + k < m->size; k++) v |= (uint32_t)m->data[o + k] << 8 * k;
    return v;
}

uint32_t rc_u16(const RcModule *m, uint32_t addr) { return read_le(m, addr, 2); }
uint32_t rc_u32(const RcModule *m, uint32_t addr) { return read_le(m, addr, 4); }

/* m.functions[addr] = f: a known address keeps its place. */
static int put_function(RcModule *m, uint32_t addr, uint32_t size, int thumb, int unknown) {
    int k = rc_map_get(&m->function_at, addr);
    if (k < 0) {
        if (m->function_count == m->function_cap) {
            int cap = m->function_cap ? m->function_cap * 2 : 256;
            RcFunction *f = SDL_realloc(m->functions, (size_t)cap * sizeof *f);
            if (!f) return 0;
            m->functions = f, m->function_cap = cap;
        }
        k = m->function_count++;
        if (!rc_map_put(&m->function_at, addr, k)) return 0;
    }
    RcFunction *f = &m->functions[k];
    f->module = m, f->addr = addr, f->size = size, f->thumb = (uint8_t)thumb, f->unknown = (uint8_t)unknown;
    SDL_snprintf(f->cname, sizeof f->cname, "f_%s_%08x", m->name, addr);
    return 1;
}

static int put_reloc(RcModule *m, const RcReloc *r) {
    int k = rc_map_get(&m->reloc_at, r->from);
    if (k < 0) {
        if (m->reloc_count == m->reloc_cap) {
            int cap = m->reloc_cap ? m->reloc_cap * 2 : 256;
            RcReloc *rs = SDL_realloc(m->relocs, (size_t)cap * sizeof *rs);
            if (!rs) return 0;
            m->relocs = rs, m->reloc_cap = cap;
        }
        k = m->reloc_count++;
        if (!rc_map_put(&m->reloc_at, r->from, k)) return 0;
    }
    m->relocs[k] = *r;
    return 1;
}

RcModule *rc_module(const RcProject *p, const char *name) {
    for (int i = 0; i < p->count; i++)
        if (!SDL_strcmp(p->modules[i].name, name)) return &p->modules[i];
    return NULL;
}

const RcFunction *rc_function_at(const RcModule *m, uint32_t addr) {
    int k = rc_map_get(&m->function_at, addr);
    return k < 0 ? NULL : &m->functions[k];
}

const RcFunction *rc_function_containing(const RcModule *m, uint32_t addr) {
    int lo = 0, hi = m->function_count; /* bisect_right over the starts, then the one before */
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        if (m->sorted[mid]->addr <= addr) lo = mid + 1;
        else hi = mid;
    }
    if (lo == 0) return NULL;
    const RcFunction *f = m->sorted[lo - 1];
    uint64_t end = (uint64_t)f->addr + f->size;
    if (end < (uint64_t)f->addr + 1) end = (uint64_t)f->addr + 1;
    return f->addr <= addr && addr < end ? f : NULL;
}

const RcReloc *rc_reloc_at(const RcModule *m, uint32_t from) {
    int k = rc_map_get(&m->reloc_at, from);
    return k < 0 ? NULL : &m->relocs[k];
}

int rc_label_thumb(const RcModule *m, uint32_t addr) { return rc_map_get(&m->labels, addr); }

/* ---- config files ---- */

/* Next line of text (cut in place at its end), stripped of surrounding white space; NULL at the end. */
static char *next_line(char **at) {
    char *s = *at;
    if (!s || !*s) return NULL;
    char *e = s + strcspn(s, "\n");
    *at = *e ? e + 1 : e;
    *e = 0;
    while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\v' || *s == '\f') s++;
    char *t = s + SDL_strlen(s);
    while (t > s && (t[-1] == ' ' || t[-1] == '\t' || t[-1] == '\r' || t[-1] == '\v' || t[-1] == '\f')) *--t = 0;
    return s;
}

static int is_word(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'; }
static int is_hex(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }

/* A region's config holds the files that differ from the USA one in config/arm9. */
static void config_file(char *out, size_t n, const char *root, const char *region, const char *dir, const char *file) {
    SDL_snprintf(out, n, "%s/config/regions/%s/arm9/%s%s%s", root, region, dir, *dir ? "/" : "", file);
    SDL_PathInfo info;
    if (!SDL_GetPathInfo(out, &info)) SDL_snprintf(out, n, "%s/config/arm9/%s%s%s", root, dir, *dir ? "/" : "", file);
}

/* symbols.txt: "<name> kind:<kind>[(<args>)]... addr:0x<hex>" (dsdconfig.py's _SYM_RE). */
static int load_symbols(RcModule *m, const char *path, char *err, size_t n) {
    char *text = SDL_LoadFile(path, NULL);
    if (!text) return fail(err, n, "cannot read %s", path);
    char *at = text;
    int ok = 1;
    for (char *line; ok && (line = next_line(&at));) {
        char *sp = line;
        while (*sp && *sp != ' ' && *sp != '\t' && *sp != '\n') sp++;
        if (sp == line || SDL_strncmp(sp, " kind:", 6)) continue;
        char *kind = sp + 6, *k = kind;
        while (is_word(*k)) k++;
        if (k == kind) continue;
        size_t kind_len = (size_t)(k - kind);
        char args[128] = "";
        if (*k == '(') {
            char *close = SDL_strchr(k + 1, ')');
            if (close) {
                size_t len = SDL_min((size_t)(close - k - 1), sizeof args - 1);
                memcpy(args, k + 1, len), args[len] = 0;
            }
        }
        char *addr_at = NULL; /* the last " addr:0x<hex>" ('.*' is greedy) */
        for (char *s = k; (s = SDL_strstr(s, " addr:0x")); s++)
            if (is_hex(s[8])) addr_at = s + 8;
        if (!addr_at) continue;
        uint32_t addr = (uint32_t)SDL_strtoul(addr_at, NULL, 16);
        if (kind_len == 8 && !SDL_strncmp(kind, "function", 8)) {
            char *sz = SDL_strstr(args, "size=0x");
            uint32_t size = sz ? (uint32_t)SDL_strtoul(sz + 7, NULL, 16) : 0;
            ok = put_function(m, addr, size, !SDL_strncmp(args, "thumb", 5), SDL_strstr(args, "unknown") != NULL);
        } else if (kind_len == 5 && !SDL_strncmp(kind, "label", 5)) {
            ok = rc_map_put(&m->labels, addr, !SDL_strncmp(args, "thumb", 5));
        }
    }
    SDL_free(text);
    return ok ? 1 : fail(err, n, "out of memory reading %s", path);
}

/* relocs.txt: "from:0x<hex> kind:<kind> to:0x<hex>[ add:<n>] module:<name>[(<ids>)]" (_REL_RE). */
static int load_relocs(RcModule *m, const char *path, char *err, size_t n) {
    char *text = SDL_LoadFile(path, NULL);
    if (!text) return fail(err, n, "cannot read %s", path);
    char *at = text;
    int ok = 1;
    for (char *line; ok && (line = next_line(&at));) {
        RcReloc r = {0};
        char *s = line, *e;
        if (SDL_strncmp(s, "from:0x", 7) || !is_hex(s[7])) continue;
        r.from = (uint32_t)SDL_strtoul(s + 7, &e, 16);
        if (SDL_strncmp(e, " kind:", 6) || !is_word(e[6])) continue;
        s = e + 6, e = s;
        while (is_word(*e)) e++;
        SDL_snprintf(r.kind, sizeof r.kind, "%.*s", (int)(e - s), s);
        if (SDL_strncmp(e, " to:0x", 6) || !is_hex(e[6])) continue;
        r.to = (uint32_t)SDL_strtoul(e + 6, &e, 16);
        if (!SDL_strncmp(e, " add:", 5)) { /* -?0x<hex> */
            char *a = e + 5;
            if (*a == '-') a++;
            if (SDL_strncmp(a, "0x", 2) || !is_hex(a[2])) continue;
            a += 2;
            while (is_hex(*a)) a++;
            e = a;
        }
        if (SDL_strncmp(e, " module:", 8) || !is_word(e[8])) continue;
        s = e + 8, e = s;
        while (is_word(*e)) e++;
        char mod[32];
        SDL_snprintf(mod, sizeof mod, "%.*s", (int)(e - s), s);
        char ids[256] = "";
        if (*e == '(') {
            char *c = e + 1;
            while ((*c >= '0' && *c <= '9') || *c == ',') c++;
            if (*c == ')' && c > e + 1) SDL_snprintf(ids, sizeof ids, "%.*s", (int)(c - e - 1), e + 1);
        }
        if (!SDL_strcmp(mod, "overlay") || !SDL_strcmp(mod, "overlays")) {
            for (char *id = ids; *id;) {
                if (r.module_count == RC_RELOC_MODULES_MAX) return SDL_free(text), fail(err, n, "too many modules in %s", path);
                SDL_snprintf(r.modules[r.module_count++], 8, "ov%03d", SDL_atoi(id));
                id += strcspn(id, ",");
                if (*id) id++;
            }
        } else if (SDL_strcmp(mod, "none")) {
            SDL_snprintf(r.modules[r.module_count++], 8, "%s", mod);
        }
        ok = put_reloc(m, &r);
    }
    SDL_free(text);
    return ok ? 1 : fail(err, n, "out of memory reading %s", path);
}

/* ---- extra modules (extracode.py) ---- */

typedef struct AddrSet { uint64_t *v; int count, cap; } AddrSet;

static int set_has(const AddrSet *s, uint64_t a) {
    for (int i = 0; i < s->count; i++)
        if (s->v[i] == a) return 1;
    return 0;
}

static int set_add(AddrSet *s, uint64_t a) {
    if (set_has(s, a)) return 1;
    if (s->count == s->cap) {
        int cap = s->cap ? s->cap * 2 : 64;
        uint64_t *v = SDL_realloc(s->v, (size_t)cap * sizeof *v);
        if (!v) return 0;
        s->v = v, s->cap = cap;
    }
    s->v[s->count++] = a;
    return 1;
}

static int cmp_u64(const void *a, const void *b) {
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return x < y ? -1 : x > y;
}

static int64_t sext(uint32_t v, int bits) {
    int64_t m = (int64_t)1 << (bits - 1);
    return (int64_t)(v & (m - 1)) - (int64_t)(v & m);
}

/* Recursive descent over ARM code from start, adding BL targets inside the module to entries. */
static int walk(const RcModule *m, uint64_t start, AddrSet *entries, uint8_t *seen) {
    AddrSet work = {0};
    int ok = set_add(&work, start); /* a list here: popped from the end */
    while (ok && work.count) {
        int64_t a = (int64_t)work.v[--work.count];
        while (rc_contains(m, a) && !seen[a - m->base]) {
            seen[a - m->base] = 1;
            uint32_t w = rc_u32(m, (uint32_t)a), cond = w >> 28, top = (w >> 25) & 7;
            if (top == 5) {
                int64_t target = a + 8 + sext(w & 0xFFFFFF, 24) * 4;
                if (cond == 0xF) { /* BLX imm: Thumb target, not expected in this code */
                    a += 4;
                    continue;
                }
                if (w & (1u << 24)) {
                    if (rc_contains(m, target)) ok &= set_add(entries, (uint64_t)target);
                } else {
                    if (rc_contains(m, target)) { /* the work list keeps duplicates, as Python's list does */
                        if (work.count == work.cap) {
                            int cap = work.cap ? work.cap * 2 : 64;
                            uint64_t *v = SDL_realloc(work.v, (size_t)cap * sizeof *v);
                            if (!v) { ok = 0; break; }
                            work.v = v, work.cap = cap;
                        }
                        work.v[work.count++] = (uint64_t)target;
                    }
                    if (cond == 0xE) break;
                }
            }
            if (cond == 0xE && ((w & 0x0FFFFFFF) == 0x012FFF1E || (w & 0x0E108000) == 0x08108000 ||
                                (w & 0x0FFFFFFF) == 0x01A0F00E))
                break; /* bx lr, pop {..., pc}, ldm ...{pc}, mov pc, lr */
            a += 4;
        }
    }
    SDL_free(work.v);
    return ok;
}

static int load_extra(RcProject *p, int cap, const char *path, char *err, size_t n) {
    char *text = SDL_LoadFile(path, NULL);
    if (!text) return fail(err, n, "cannot read %s", path);
    char *at = text;
    int extra = 0, ok = 1;
    for (char *line; ok && (line = next_line(&at));) {
        line[strcspn(line, "#")] = 0;
        char *fields[16];
        int nf = 0;
        for (char *t = SDL_strtok_r(line, " \t", &line); t && nf < 16; t = SDL_strtok_r(NULL, " \t", &line)) fields[nf++] = t;
        if (!nf) continue;
        if (nf < 5) { ok = fail(err, n, "extra_code.txt: a short line (%s)", fields[0]); break; }
        const RcModule *sm = rc_module(p, fields[1]);
        if (!sm) { ok = fail(err, n, "extra_code.txt: no module %s", fields[1]); break; }
        uint32_t src = (uint32_t)SDL_strtoul(fields[2], NULL, 16), size = (uint32_t)SDL_strtoul(fields[3], NULL, 16);
        uint32_t load = (uint32_t)SDL_strtoul(fields[4], NULL, 16), o = src - sm->base;
        if (p->count == cap) { ok = fail(err, n, "extra_code.txt: too many modules%s", ""); break; }
        RcModule *m = &p->modules[p->count++];
        SDL_zerop(m);
        SDL_snprintf(m->name, sizeof m->name, "%s", fields[0]);
        m->base = load, m->whole = 1, m->overlay_id = EXTRA_OVERLAY_ID_BASE + extra++;
        m->data = sm->data + SDL_min(o, sm->size); /* sm.data[o:o + size]: cut at its end */
        m->size = o < sm->size ? SDL_min(size, sm->size - o) : 0;
        AddrSet entries = {0};
        for (int i = 5; i < nf && ok; i++) {
            if (!SDL_strncmp(fields[i], "entry=", 6)) {
                ok = set_add(&entries, SDL_strtoul(fields[i] + 6, NULL, 16));
            } else if (!SDL_strncmp(fields[i], "table=", 6)) {
                char *e;
                uint32_t taddr = (uint32_t)SDL_strtoul(fields[i] + 6, &e, 16);
                int count = *e == ':' ? SDL_atoi(e + 1) : 0;
                for (int k = 0; k < count && ok; k++) {
                    uint32_t off = taddr - load + 4 * k;
                    if (off + 4 > m->size) { ok = fail(err, n, "extra_code.txt: table outside %s", m->name); break; }
                    ok = set_add(&entries, (uint64_t)taddr + rc_u32(m, load + off));
                }
            }
        }
        if (ok && load == src)
            for (int i = 0; i < sm->function_count && ok; i++) {
                const RcFunction *f = &sm->functions[i];
                if (f->addr >= load && f->addr < (uint64_t)load + size && !f->thumb) ok = set_add(&entries, f->addr);
            }
        for (uint64_t a = load; ok && a + 3 < (uint64_t)load + size; a += 4)
            if ((rc_u32(m, (uint32_t)a) & 0xFFFF4000) == 0xE92D4000) ok = set_add(&entries, a); /* push {..., lr} */
        uint8_t *seen = SDL_calloc(m->size ? m->size : 1, 1);
        AddrSet done = {0};
        if (!seen) ok = 0;
        while (ok) { /* while entries - done: walk sorted(entries - done) */
            AddrSet todo = {0};
            for (int i = 0; i < entries.count && ok; i++)
                if (!set_has(&done, entries.v[i])) ok = set_add(&todo, entries.v[i]);
            if (!todo.count) break;
            SDL_qsort(todo.v, (size_t)todo.count, sizeof *todo.v, cmp_u64);
            for (int i = 0; i < todo.count && ok; i++) ok = set_add(&done, todo.v[i]) && walk(m, todo.v[i], &entries, seen);
            SDL_free(todo.v);
        }
        SDL_free(seen), SDL_free(done.v);
        if (ok) {
            AddrSet starts = {0};
            for (int i = 0; i < entries.count && ok; i++)
                if (rc_contains(m, (int64_t)entries.v[i])) ok = set_add(&starts, entries.v[i]);
            SDL_qsort(starts.v, (size_t)starts.count, sizeof *starts.v, cmp_u64);
            for (int i = 0; i < starts.count && ok; i++) {
                uint64_t end = i + 1 < starts.count ? starts.v[i + 1] : (uint64_t)m->base + m->size;
                ok = put_function(m, (uint32_t)starts.v[i], (uint32_t)(end - starts.v[i]), 0, 0);
            }
            SDL_free(starts.v);
        }
        SDL_free(entries.v);
        if (!ok && !err[0]) fail(err, n, "out of memory in %s", m->name);
    }
    SDL_free(text);
    return ok;
}

static int cmp_function(const void *a, const void *b) {
    uint32_t x = (*(const RcFunction *const *)a)->addr, y = (*(const RcFunction *const *)b)->addr;
    return x < y ? -1 : x > y;
}

int rc_project_load(RcProject *p, const RomImage *img, const char *root, const char *recomp_dir, const char *region,
                    char *err, size_t n) {
    SDL_zerop(p);
    err[0] = 0;
    if (SDL_strcmp(region, "YQUE") && SDL_strcmp(region, "YQUP") && SDL_strcmp(region, "YQUJ"))
        return fail(err, n, "game code %s is not a known version of the game", region);
    SDL_snprintf(p->region, sizeof p->region, "%s", region);
    p->entry = img->entry;
    int cap = img->count + 16;
    p->modules = SDL_calloc((size_t)cap, sizeof *p->modules); /* never moved: functions point at their module */
    if (!p->modules) return fail(err, n, "out of memory%s", "");
    for (int i = 0; i < img->count; i++) {
        const RomModule *rm = &img->modules[i];
        RcModule *m = &p->modules[p->count++];
        SDL_snprintf(m->name, sizeof m->name, "%s", rm->name);
        m->base = rm->base, m->size = rm->size, m->data = rm->data, m->overlay_id = rm->overlay_id;
        char dir[32], path[1024];
        if (i == 0) dir[0] = 0;
        else if (rm->overlay_id < 0) SDL_snprintf(dir, sizeof dir, "%s", rm->name);
        else SDL_snprintf(dir, sizeof dir, "overlays/%s", rm->name);
        config_file(path, sizeof path, root, region, dir, "symbols.txt");
        if (!load_symbols(m, path, err, n)) return rc_project_free(p), 0;
        config_file(path, sizeof path, root, region, dir, "relocs.txt");
        if (!load_relocs(m, path, err, n)) return rc_project_free(p), 0;
    }
    char path[1024];
    SDL_snprintf(path, sizeof path, "%s/extra_code.txt", recomp_dir);
    if (!load_extra(p, cap, path, err, n)) return rc_project_free(p), 0;
    for (int i = 0; i < p->count; i++) { /* sorted index; unknown functions (size 0) reach the next one */
        RcModule *m = &p->modules[i];
        m->sorted = SDL_malloc((size_t)(m->function_count ? m->function_count : 1) * sizeof *m->sorted);
        if (!m->sorted) return rc_project_free(p), fail(err, n, "out of memory%s", "");
        for (int k = 0; k < m->function_count; k++) m->sorted[k] = &m->functions[k];
        SDL_qsort(m->sorted, (size_t)m->function_count, sizeof *m->sorted, cmp_function);
        for (int k = 0; k < m->function_count; k++)
            if (!m->sorted[k]->size)
                m->sorted[k]->size = (k + 1 < m->function_count ? m->sorted[k + 1]->addr : m->base + m->size) - m->sorted[k]->addr;
    }
    return 1;
}

void rc_project_free(RcProject *p) {
    for (int i = 0; i < p->count; i++) {
        RcModule *m = &p->modules[i];
        SDL_free(m->functions), SDL_free(m->sorted), SDL_free(m->relocs);
        rc_map_free(&m->function_at), rc_map_free(&m->labels), rc_map_free(&m->reloc_at);
    }
    SDL_free(p->modules);
    SDL_zerop(p);
}

/* ---- overrides.txt ---- */

const RcOverride *rc_override(const RcOverrides *o, const char *module, uint32_t addr) {
    for (int i = 0; i < o->count; i++)
        if (o->items[i].addr == addr && !SDL_strcmp(o->items[i].module, module)) return &o->items[i];
    return NULL;
}

int rc_overrides_load(RcOverrides *o, const RcProject *p, const char *path, char *err, size_t n) {
    SDL_zerop(o);
    char *text = SDL_LoadFile(path, NULL);
    if (!text) return fail(err, n, "cannot read %s", path);
    char *at = text;
    int ok = 1;
    for (char *line; ok && (line = next_line(&at));) {
        line[strcspn(line, "#")] = 0;
        char *fields[16];
        int nf = 0;
        for (char *t = SDL_strtok_r(line, " \t", &line); t && nf < 16; t = SDL_strtok_r(NULL, " \t", &line)) fields[nf++] = t;
        if (!nf) continue;
        if (nf < 3) { ok = fail(err, n, "overrides.txt: a short line (%s)", fields[0]); break; }
        const char *addr = fields[1];
        int wrap = 0;
        for (int i = 3; i < nf; i++) {
            if (!SDL_strcmp(p->region, "YQUJ") && !SDL_strncmp(fields[i], "jp=", 3)) addr = fields[i] + 3;
            if (!SDL_strcmp(fields[i], "wrap")) wrap = 1;
        }
        uint32_t a = (uint32_t)SDL_strtoul(addr, NULL, 16);
        RcOverride *have = (RcOverride *)rc_override(o, fields[0], a);
        if (!have) {
            RcOverride *items = SDL_realloc(o->items, (size_t)(o->count + 1) * sizeof *items);
            if (!items) { ok = fail(err, n, "out of memory%s", ""); break; }
            o->items = items, have = &items[o->count++];
            SDL_snprintf(have->module, sizeof have->module, "%s", fields[0]);
            have->addr = a, have->wrap = 0;
        }
        SDL_snprintf(have->name, sizeof have->name, "%s", fields[2]);
        have->wrap |= wrap; /* wrapped.add(key) only adds: a later line without wrap does not clear it */
    }
    SDL_free(text);
    for (int i = 0; ok && i < o->count; i++) {
        const RcModule *m = rc_module(p, o->items[i].module);
        if (!m || !rc_function_at(m, o->items[i].addr)) {
            char where[64];
            SDL_snprintf(where, sizeof where, "%s 0x%08x", o->items[i].module, o->items[i].addr);
            ok = fail(err, n, "overrides.txt: no function at %s", where);
        }
    }
    if (!ok) rc_overrides_free(o);
    return ok;
}

void rc_overrides_free(RcOverrides *o) {
    SDL_free(o->items);
    SDL_zerop(o);
}
