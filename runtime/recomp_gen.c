/* The phone's copy of tools/recomp/recomp.py (recomp_gen.h): every function translated (recomp_translate.c), the
 * extra entry copies that calls into a function's middle need, then the files: the C sources in chunks of 250
 * functions per module, funcs.h, dispatch.c and sources.cmake. The order of everything follows the Python's, so
 * the files come out byte for byte the same. */
#include <SDL3/SDL.h>
#include <stdarg.h>
#include <string.h>

#include "recomp_gen.h"
#include "recomp_project.h"
#include "recomp_translate.h"

#define CHUNK_FUNCS 250
#define SIG_BYTES 64 /* code bytes hashed to recognise which overlay is resident */

typedef struct Entry { /* an entry copy: function f translated from target */
    const RcFunction *f;
    uint32_t target;
    char name[48];     /* <f's cname>_e<target> */
} Entry;

typedef struct Unit {
    int module;        /* index in the project */
    char name[48];
    char *text;
    int any;           /* a whole module's any-entry function */
} Unit;

struct RcGen {
    RcProject p;
    RcOverrides o;
    Entry *entries;    /* in the order first asked for */
    int n_entries, cap_entries;
    int *pending;      /* entries not translated yet, taken from the end */
    int n_pending;
    int oom;
};

static const char *cname(const RcGen *g, const RcFunction *f) {
    const RcOverride *o = rc_override(&g->o, f->module->name, f->addr);
    return o ? o->name : f->cname;
}

static const char *entry_name(RcGen *g, const RcFunction *f, uint32_t target) {
    for (int i = 0; i < g->n_entries; i++)
        if (g->entries[i].f == f && g->entries[i].target == target) return g->entries[i].name;
    if (g->n_entries == g->cap_entries) {
        int cap = g->cap_entries ? g->cap_entries * 2 : 16;
        Entry *e = SDL_realloc(g->entries, (size_t)cap * sizeof *e);
        int *p = SDL_realloc(g->pending, (size_t)cap * sizeof *p);
        if (e) g->entries = e;
        if (p) g->pending = p;
        if (!e || !p) {
            g->oom = 1;
            return NULL;
        }
        g->cap_entries = cap;
    }
    Entry *e = &g->entries[g->n_entries];
    e->f = f, e->target = target;
    SDL_snprintf(e->name, sizeof e->name, "%s_e%08x", f->cname, target);
    g->pending[g->n_pending++] = g->n_entries++;
    return e->name;
}

const char *rc_gen_resolve(RcGen *g, const RcModule *m, uint32_t from, int64_t target) {
    const RcModule *candidates[64];
    int n = 0;
    const RcReloc *r = rc_reloc_at(m, from);
    if (r) {
        if (r->module_count != 1) return NULL;
        const RcModule *rm = rc_module(&g->p, r->modules[0]);
        if (rm) candidates[n++] = rm;
    } else {
        if (rc_contains(m, target)) candidates[n++] = m;
        for (int i = 0; i < g->p.count && n < 64; i++) /* the always resident modules (main, ITCM, DTCM) */
            if (g->p.modules[i].overlay_id < 0 && rc_contains(&g->p.modules[i], target)) candidates[n++] = &g->p.modules[i];
    }
    if (target < 0 || target > 0xFFFFFFFFll) return NULL;
    for (int i = 0; i < n; i++) {
        if (candidates[i]->whole) return NULL; /* reached through the module's any-entry at run time */
        const RcFunction *f = rc_function_containing(candidates[i], (uint32_t)target);
        if (!f) continue;
        return f->addr == target ? cname(g, f) : entry_name(g, f, (uint32_t)target);
    }
    return NULL;
}

/* ---- output ---- */

typedef struct Buf {
    char *s;
    size_t len, cap;
    int oom;
} Buf;

static void put(Buf *b, const char *s, size_t n) {
    if (b->len + n + 1 > b->cap) {
        size_t cap = (b->len + n + 1) * 2;
        char *ns = SDL_realloc(b->s, cap);
        if (!ns) {
            b->oom = 1;
            return;
        }
        b->s = ns, b->cap = cap;
    }
    memcpy(b->s + b->len, s, n);
    b->len += n;
    b->s[b->len] = 0;
}

static void puts_(Buf *b, const char *s) { put(b, s, SDL_strlen(s)); }

static void putf(Buf *b, const char *fmt, ...) {
    char line[1024];
    va_list ap;
    va_start(ap, fmt);
    int n = SDL_vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= sizeof line) b->oom = 1;
    else put(b, line, (size_t)n);
}

static int save(Buf *b, const char *dir, const char *name, char *err, size_t n) {
    char path[1024];
    SDL_snprintf(path, sizeof path, "%s/%s", dir, name);
    int ok = !b->oom && SDL_SaveFile(path, b->s ? b->s : "", b->len);
    if (!ok) SDL_snprintf(err, n, b->oom ? "out of memory writing %s" : "cannot write %s", path);
    SDL_free(b->s);
    SDL_zerop(b);
    return ok;
}

static uint32_t fnv1a(const uint8_t *p, size_t n) {
    uint32_t h = 0x811C9DC5u;
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 0x01000193u;
    return h;
}

typedef struct Row {
    uint32_t addr;
    const char *name;
    uint32_t end;
} Row;

static int cmp_row(const void *a, const void *b) { /* Python's tuple order: address, then name, then end */
    const Row *x = a, *y = b;
    if (x->addr != y->addr) return x->addr < y->addr ? -1 : 1;
    int c = SDL_strcmp(x->name, y->name);
    if (c) return c;
    return x->end < y->end ? -1 : x->end > y->end;
}

static int cmp_str(const void *a, const void *b) { return SDL_strcmp(*(const char *const *)a, *(const char *const *)b); }

static int cmp_override(const void *a, const void *b) { /* sorted(wrapped): module, then address */
    const RcOverride *x = *(const RcOverride *const *)a, *y = *(const RcOverride *const *)b;
    int c = SDL_strcmp(x->module, y->module);
    if (c) return c;
    return x->addr < y->addr ? -1 : x->addr > y->addr;
}

static int add_unit(Unit **units, int *n, int *cap, int module, const char *name, char *text, int any) {
    if (!text) return 0;
    if (*n == *cap) {
        int c = *cap ? *cap * 2 : 1024;
        Unit *u = SDL_realloc(*units, (size_t)c * sizeof *u);
        if (!u) return SDL_free(text), 0;
        *units = u, *cap = c;
    }
    Unit *u = &(*units)[(*n)++];
    u->module = module, u->text = text, u->any = any;
    SDL_snprintf(u->name, sizeof u->name, "%s", name);
    return 1;
}

static int write_all(RcGen *g, Unit *units, int n_units, char **any_names, const char *out, char *err, size_t n) {
    RcProject *p = &g->p;
    Buf b = {0};
    /* funcs.h */
    puts_(&b, "/* Generated by tools/recomp. Do not edit. */\n#pragma once\n#include \"recomp.h\"\n\n");
    for (int i = 0; i < n_units; i++) {
        if (units[i].any) putf(&b, "void %s(CPU *cpu, uint32_t entry);\n", units[i].name);
        else putf(&b, "void %s(CPU *cpu);\n", units[i].name);
    }
    const char **names = SDL_malloc(sizeof *names * (size_t)(g->o.count + 1));
    if (!names) return SDL_snprintf(err, n, "out of memory"), 0;
    int n_names = 0;
    for (int i = 0; i < g->o.count; i++) names[n_names++] = g->o.items[i].name;
    SDL_qsort(names, (size_t)n_names, sizeof *names, cmp_str);
    for (int i = 0; i < n_names; i++) /* runtime functions, imported from the executable */
        if (!i || SDL_strcmp(names[i], names[i - 1])) putf(&b, "RT_API void %s(CPU *cpu);\n", names[i]);
    SDL_free(names);
    if (!save(&b, out, "funcs.h", err, n)) return 0;

    /* the sources, by module in the order each first has a unit, CHUNK_FUNCS units a file */
    int *order = SDL_malloc(sizeof *order * (size_t)(p->count + 1)), n_order = 0;
    int *idx = SDL_malloc(sizeof *idx * (size_t)(n_units + 1));
    char (*files)[32] = SDL_malloc(sizeof *files * (size_t)(n_units / CHUNK_FUNCS + p->count + 2));
    int n_files = 0, ok = order && idx && files;
    for (int i = 0; ok && i < n_units; i++) {
        int seen = 0;
        for (int k = 0; k < n_order; k++) seen |= order[k] == units[i].module;
        if (!seen) order[n_order++] = units[i].module;
    }
    for (int k = 0; ok && k < n_order; k++) {
        int m = order[k], count = 0;
        for (int i = 0; i < n_units; i++)
            if (units[i].module == m) idx[count++] = i;
        for (int c = 0; ok && c < count; c += CHUNK_FUNCS) {
            SDL_snprintf(files[n_files], sizeof files[n_files], "%s_%02d.c", p->modules[m].name, c / CHUNK_FUNCS);
            puts_(&b, "/* Generated by tools/recomp. Do not edit. */\n#include \"funcs.h\"\n\n");
            for (int i = c; i < count && i < c + CHUNK_FUNCS; i++) {
                puts_(&b, units[idx[i]].text);
                puts_(&b, "\n\n");
            }
            ok = save(&b, out, files[n_files++], err, n);
        }
    }
    SDL_free(order), SDL_free(idx);
    if (!ok) {
        if (!err[0]) SDL_snprintf(err, n, "out of memory");
        return SDL_free(files), 0;
    }

    /* dispatch.c: every function and entry copy by address, with a hash of its first code bytes */
    puts_(&b, "/* Generated by tools/recomp. Do not edit. */\n#include \"funcs.h\"\n#include \"dispatch.h\"\n\n");
    Buf mods = {0};
    for (int mi = 0; mi < p->count; mi++) {
        const RcModule *m = &p->modules[mi];
        Row *rows = SDL_malloc(sizeof *rows * (size_t)(m->function_count + g->n_entries + 1));
        if (!rows) return SDL_free(files), SDL_snprintf(err, n, "out of memory"), 0;
        int nr = 0;
        for (int k = 0; k < m->function_count; k++) { /* emitted, or overridden: every one */
            const RcFunction *f = &m->functions[k];
            rows[nr++] = (Row){f->addr, cname(g, f), f->addr + f->size};
        }
        for (int e = 0; e < g->n_entries; e++)
            if (g->entries[e].f->module == m) rows[nr++] = (Row){g->entries[e].target, g->entries[e].name, g->entries[e].f->addr + g->entries[e].f->size};
        SDL_qsort(rows, (size_t)nr, sizeof *rows, cmp_row);
        putf(&b, "static const RtFuncEntry funcs_%s[] = {\n", m->name);
        for (int r = 0; r < nr; r++) {
            int64_t len = SIG_BYTES, a = rows[r].addr, mend = (int64_t)m->base + m->size;
            if ((int64_t)rows[r].end - a < len) len = (int64_t)rows[r].end - a;
            if (mend - a < len) len = mend - a;
            if (len < 1) len = 1;
            int64_t o = a - m->base, avail = (int64_t)m->size - o; /* data[o:o + n]: cut at its end */
            size_t hn = (size_t)(o < 0 ? 0 : avail < len ? (avail < 0 ? 0 : avail) : len);
            putf(&b, "    {0x%08xu, %d, 0x%08xu, %s},\n", rows[r].addr, (int)len, fnv1a(m->data + (o < 0 ? 0 : o), hn), rows[r].name);
        }
        if (!nr) puts_(&b, "    {0, 0, 0, 0},\n");
        puts_(&b, "};\n\n");
        const char *any = any_names[mi] ? any_names[mi] : "NULL";
        int ov = m->overlay_id;
        putf(&mods, "    {\"%s\", %d, 0x%08xu, 0x%08xu, funcs_%s, %d, %s},", m->name, ov, m->base, m->base + m->size, m->name, nr, any);
        if (mi + 1 < p->count) puts_(&mods, "\n");
        SDL_free(rows);
    }
    puts_(&b, "static const RtModule modules[] = {\n");
    puts_(&b, mods.s ? mods.s : "");
    puts_(&b, "\n};\n\n");
    int bad_mods = mods.oom;
    SDL_free(mods.s);
    /* the recompiled originals of `wrap` overrides, which the runtime functions call */
    const RcOverride **wrapped = SDL_malloc(sizeof *wrapped * (size_t)(g->o.count + 1));
    int n_wrapped = 0;
    if (!wrapped) return SDL_free(files), SDL_snprintf(err, n, "out of memory"), 0;
    for (int i = 0; i < g->o.count; i++)
        if (g->o.items[i].wrap) wrapped[n_wrapped++] = &g->o.items[i];
    SDL_qsort(wrapped, (size_t)n_wrapped, sizeof *wrapped, cmp_override);
    puts_(&b, "static const RtWrapped wrapped[] = {\n");
    for (int i = 0; i < n_wrapped; i++) {
        const RcFunction *f = rc_function_at(rc_module(p, wrapped[i]->module), wrapped[i]->addr);
        putf(&b, "    {\"%s\", 0x%08xu, %s},", wrapped[i]->module, wrapped[i]->addr, f->cname);
        if (i + 1 < n_wrapped) puts_(&b, "\n");
    }
    if (!n_wrapped) puts_(&b, "    {0, 0, 0},");
    puts_(&b, "\n};\n\n");
    putf(&b, "RT_GAME_EXPORT const RtGame egg_game = {RT_API_VERSION, \"%s\", modules, %d, 0x%08xu, wrapped, %d};\n",
         p->region, p->count, p->entry, n_wrapped);
    SDL_free(wrapped);
    if (bad_mods) b.oom = 1;
    if (!save(&b, out, "dispatch.c", err, n)) return SDL_free(files), 0;

    puts_(&b, "set(GEN_SOURCES\n");
    for (int i = 0; i < n_files; i++) putf(&b, "    ${GEN_DIR}/%s\n", files[i]);
    puts_(&b, "    ${GEN_DIR}/dispatch.c\n)\n");
    SDL_free(files);
    return save(&b, out, "sources.cmake", err, n);
}

int recomp_generate(const RomImage *img, const char *root, const char *recomp_dir, const char *region,
                    const char *out_dir, char *err, size_t err_size) {
    RcGen g = {0};
    err[0] = 0;
    char path[1024];
    if (!rc_project_load(&g.p, img, root, recomp_dir, region, err, err_size)) return 0;
    SDL_snprintf(path, sizeof path, "%s/overrides.txt", recomp_dir);
    if (!rc_overrides_load(&g.o, &g.p, path, err, err_size)) return rc_project_free(&g.p), 0;
    if (!SDL_CreateDirectory(out_dir)) {
        SDL_snprintf(err, err_size, "cannot make %s", out_dir);
        return rc_overrides_free(&g.o), rc_project_free(&g.p), 0;
    }
    Unit *units = NULL;
    int n_units = 0, cap_units = 0, ok = 1;
    char **any_names = SDL_calloc((size_t)g.p.count + 1, sizeof *any_names);
    if (!any_names) ok = 0;
    for (int mi = 0; ok && mi < g.p.count; mi++) {
        RcModule *m = &g.p.modules[mi];
        if (m->whole) {
            SDL_asprintf(&any_names[mi], "m_%s_any", m->name);
            RcFunction whole = {m, m->base, m->size, 0, 0, ""};
            SDL_snprintf(whole.cname, sizeof whole.cname, "f_%s_%08x", m->name, m->base);
            ok = any_names[mi] && add_unit(&units, &n_units, &cap_units, mi, any_names[mi],
                                           rc_translate(&g, &whole, m->base, any_names[mi], any_names[mi]), 1);
            for (int k = 0; ok && k < m->function_count; k++) {
                const RcFunction *f = m->sorted[k];
                char *text = NULL;
                SDL_asprintf(&text, "void %s(CPU *cpu) { %s(cpu, 0x%08xu); }", f->cname, any_names[mi], f->addr);
                ok = add_unit(&units, &n_units, &cap_units, mi, f->cname, text, 0);
            }
            continue;
        }
        for (int k = 0; ok && k < m->function_count; k++) {
            const RcFunction *f = m->sorted[k];
            const RcOverride *o = rc_override(&g.o, m->name, f->addr);
            if (o && !o->wrap) continue;
            ok = add_unit(&units, &n_units, &cap_units, mi, f->cname, rc_translate(&g, f, f->addr, f->cname, NULL), 0);
        }
    }
    while (ok && g.n_pending) {
        const Entry e = g.entries[g.pending[--g.n_pending]]; /* a copy: the list may grow while it translates */
        int mi = (int)(e.f->module - g.p.modules);
        ok = add_unit(&units, &n_units, &cap_units, mi, e.name, rc_translate(&g, e.f, e.target, e.name, NULL), 0);
    }
    if (!ok || g.oom) {
        if (!err[0]) SDL_snprintf(err, err_size, "out of memory translating the game");
        ok = 0;
    }
    if (ok) ok = write_all(&g, units, n_units, any_names, out_dir, err, err_size);
    for (int i = 0; i < n_units; i++) SDL_free(units[i].text);
    SDL_free(units);
    for (int i = 0; any_names && i < g.p.count; i++) SDL_free(any_names[i]);
    SDL_free(any_names);
    SDL_free(g.entries), SDL_free(g.pending);
    rc_overrides_free(&g.o), rc_project_free(&g.p);
    return ok;
}
