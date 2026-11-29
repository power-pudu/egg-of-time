/* Test of the phone's game build steps against the PC's tools, for each version of the game:
 *
 *   gen_test extract <rom.nds> <dsd extraction>  runtime/rom_extract.c against dsd's extraction: every module's
 *                                                address and bytes, and the entry address.
 *
 *   gen_test project <rom.nds> <root> <region> <dump>  runtime/recomp_project.c against the Python model, as
 *                                                tools/recomp/dump_project.py prints it to <dump>.
 *
 *   gen_test gen <rom.nds> <root> <region> <out> <ref>  runtime/recomp_gen.c writes <out>, which must match
 *                                                recomp.py --no-comments output in <ref> file by file.
 *
 *   cmake --build build --target gen_test && build/gen_test.exe extract rom/CT.nds extract */
#include <SDL3/SDL.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "../runtime/recomp_gen.h"
#include "../runtime/recomp_project.h"
#include "../runtime/rom_extract.h"

/* The value after "key:" on the first line holding it at or after *from (moved past it); -1 if none. */
static long long yaml_value(const char *text, const char **from, const char *key) {
    const char *p = SDL_strstr(*from, key);
    if (!p) return -1;
    p += SDL_strlen(key);
    *from = p;
    return SDL_strtoll(p, NULL, 10);
}

static char *read_text(const char *dir, const char *rel) {
    char path[1024];
    SDL_snprintf(path, sizeof path, "%s/%s", dir, rel);
    return SDL_LoadFile(path, NULL);
}

static int compare_module(const RomModule *m, const char *dir, const char *rel, long long base) {
    char path[1024];
    size_t size = 0;
    SDL_snprintf(path, sizeof path, "%s/%s", dir, rel);
    uint8_t *want = SDL_LoadFile(path, &size);
    if (!want) return printf("extract FAIL: cannot read %s\n", path), 1;
    int bad = 0;
    if ((long long)m->base != base) bad = printf("extract FAIL: %s at 0x%08x, dsd says 0x%08llx\n", m->name, m->base, base);
    else if (m->size != size) bad = printf("extract FAIL: %s is %u bytes, dsd's %zu\n", m->name, m->size, size);
    else
        for (size_t i = 0; i < size; i++)
            if (m->data[i] != want[i]) {
                bad = printf("extract FAIL: %s byte 0x%zx (0x%08zx): 0x%02x, dsd 0x%02x\n", m->name, i, m->base + i, m->data[i], want[i]);
                break;
            }
    SDL_free(want);
    return bad != 0;
}

static int test_extract(const char *rom_path, const char *dir) {
    size_t size = 0;
    uint8_t *rom = SDL_LoadFile(rom_path, &size);
    if (!rom) return printf("extract FAIL: cannot read %s\n", rom_path), 1;
    RomImage img;
    char err[256];
    Uint64 t0 = SDL_GetTicksNS();
    int ok = rom_extract(rom, size, &img, err, sizeof err);
    Uint64 t1 = SDL_GetTicksNS();
    SDL_free(rom);
    if (!ok) return printf("extract FAIL: %s\n", err), 1;
    char *arm9 = read_text(dir, "arm9/arm9.yaml"), *ovs = read_text(dir, "arm9_overlays/overlays.yaml");
    if (!arm9 || !ovs) return printf("extract FAIL: no dsd yaml in %s\n", dir), 1;
    const char *p = arm9;
    long long base = yaml_value(arm9, &p, "base_address:");
    p = arm9;
    long long entry = yaml_value(arm9, &p, "entry_function:");
    int bad = 0;
    if (entry != img.entry) bad = printf("extract FAIL: entry 0x%08x, dsd 0x%08llx\n", img.entry, entry);
    if (!bad && img.count < 3) bad = printf("extract FAIL: %d modules\n", img.count);
    if (!bad) bad = compare_module(&img.modules[0], dir, "arm9/arm9.bin", base);
    for (int k = 1; k <= 2 && !bad; k++) {
        char rel[64];
        SDL_snprintf(rel, sizeof rel, "arm9/%s.yaml", img.modules[k].name);
        char *y = read_text(dir, rel);
        if (!y) {
            bad = printf("extract FAIL: no %s\n", rel);
            break;
        }
        const char *q = y;
        long long b = yaml_value(y, &q, "base_address:");
        SDL_snprintf(rel, sizeof rel, "arm9/%s.bin", img.modules[k].name);
        bad = compare_module(&img.modules[k], dir, rel, b);
        SDL_free(y);
    }
    const char *q = ovs;
    int ov = 3;
    for (long long id; !bad && (id = yaml_value(ovs, &q, "- id:")) >= 0; ov++) {
        long long b = yaml_value(ovs, &q, "base_address:");
        if (ov >= img.count) {
            bad = printf("extract FAIL: overlay %lld missing\n", id);
            break;
        }
        if (img.modules[ov].overlay_id != id) {
            bad = printf("extract FAIL: overlay %d is id %d, dsd's %lld\n", ov - 3, img.modules[ov].overlay_id, id);
            break;
        }
        char rel[64];
        SDL_snprintf(rel, sizeof rel, "arm9_overlays/ov%03lld.bin", id);
        bad = compare_module(&img.modules[ov], dir, rel, b);
    }
    if (!bad && ov != img.count) bad = printf("extract FAIL: %d modules, dsd has %d\n", img.count, ov);
    if (!bad) printf("extract PASS (%d modules, %.1f ms)\n", img.count, (double)(t1 - t0) / 1e6);
    SDL_free(arm9), SDL_free(ovs);
    rom_image_free(&img);
    return bad != 0;
}

typedef struct Text { char *s; size_t len, cap; } Text;

static void put(Text *t, const char *fmt, ...) {
    char line[512];
    va_list ap;
    va_start(ap, fmt);
    int n = SDL_vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    if (t->len + (size_t)n + 1 > t->cap) {
        t->cap = (t->len + (size_t)n + 1) * 2;
        t->s = SDL_realloc(t->s, t->cap);
    }
    memcpy(t->s + t->len, line, (size_t)n + 1);
    t->len += (size_t)n;
}

static int cmp_u32(const void *a, const void *b) {
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return x < y ? -1 : x > y;
}

/* Compares two texts line by line; prints the first difference. */
static int same_text(const char *what, const char *got, const char *want) {
    for (int line = 1;; line++) {
        size_t a = strcspn(got, "\n"), b = strcspn(want, "\n");
        if (a != b || SDL_strncmp(got, want, a)) {
            printf("%s FAIL: line %d\n  C:      %.*s\n  Python: %.*s\n", what, line, (int)a, got, (int)b, want);
            return 0;
        }
        if (!got[a] || !want[b]) {
            if (got[a] != want[b]) return printf("%s FAIL: line %d: one text ends\n", what, line), 0;
            return 1;
        }
        got += a + 1, want += b + 1;
    }
}

static int load_rom(const char *path, RomImage *img) {
    size_t size = 0;
    uint8_t *rom = SDL_LoadFile(path, &size);
    char err[256];
    if (!rom) return printf("cannot read %s\n", path), 0;
    int ok = rom_extract(rom, size, img, err, sizeof err);
    SDL_free(rom);
    if (!ok) printf("rom_extract: %s\n", err);
    return ok;
}

static int test_project(const char *rom_path, const char *root, const char *region, const char *dump_path) {
    RomImage img;
    if (!load_rom(rom_path, &img)) return 1;
    char err[512], recomp_dir[1024];
    SDL_snprintf(recomp_dir, sizeof recomp_dir, "%s/tools/recomp", root);
    RcProject p;
    RcOverrides o;
    Uint64 t0 = SDL_GetTicksNS();
    if (!rc_project_load(&p, &img, root, recomp_dir, region, err, sizeof err)) return printf("project FAIL: %s\n", err), 1;
    char path[1100];
    SDL_snprintf(path, sizeof path, "%s/overrides.txt", recomp_dir);
    if (!rc_overrides_load(&o, &p, path, err, sizeof err)) return printf("project FAIL: %s\n", err), 1;
    Uint64 t1 = SDL_GetTicksNS();
    Text t = {0};
    put(&t, "entry %08x region %s\n", p.entry, p.region);
    for (int i = 0; i < p.count; i++) {
        const RcModule *m = &p.modules[i];
        char ov[16] = "-";
        if (m->overlay_id >= 0) SDL_snprintf(ov, sizeof ov, "%d", m->overlay_id);
        put(&t, "module %s %08x %u %s %d\n", m->name, m->base, m->size, ov, m->whole);
        for (int k = 0; k < m->function_count; k++) {
            const RcFunction *f = &m->functions[k];
            put(&t, "  f %08x %u %d %d %s\n", f->addr, f->size, f->thumb, f->unknown, f->cname);
        }
        uint32_t *keys = SDL_malloc(sizeof *keys * (size_t)(m->labels.count + m->reloc_count + 1));
        int nk = 0;
        for (uint32_t s = 0; s < m->labels.cap; s++)
            if (m->labels.vals[s] >= 0) keys[nk++] = m->labels.keys[s];
        SDL_qsort(keys, (size_t)nk, sizeof *keys, cmp_u32);
        for (int k = 0; k < nk; k++) put(&t, "  l %08x %d\n", keys[k], rc_label_thumb(m, keys[k]));
        for (int k = 0; k < m->reloc_count; k++) keys[k] = m->relocs[k].from;
        SDL_qsort(keys, (size_t)m->reloc_count, sizeof *keys, cmp_u32);
        for (int k = 0; k < m->reloc_count; k++) {
            const RcReloc *r = rc_reloc_at(m, keys[k]);
            char mods[RC_RELOC_MODULES_MAX * 8 + 1] = "";
            for (int j = 0; j < r->module_count; j++) {
                if (j) SDL_strlcat(mods, ",", sizeof mods);
                SDL_strlcat(mods, r->modules[j], sizeof mods);
            }
            put(&t, "  r %08x %s %08x %s\n", r->from, r->kind, r->to, mods);
        }
        SDL_free(keys);
    }
    for (int i = 0; i < o.count; i++) put(&t, "o %s %08x %s %d\n", o.items[i].module, o.items[i].addr, o.items[i].name, o.items[i].wrap);
    char *want = SDL_LoadFile(dump_path, NULL);
    if (!want) return printf("project FAIL: cannot read %s\n", dump_path), 1;
    int ok = same_text("project", t.s, want);
    if (ok) printf("project PASS (%d modules, %.1f ms)\n", p.count, (double)(t1 - t0) / 1e6);
    SDL_free(want), SDL_free(t.s);
    rc_overrides_free(&o), rc_project_free(&p), rom_image_free(&img);
    return !ok;
}

static SDL_EnumerationResult SDLCALL list_file(void *user, const char *dir, const char *name) {
    (void)dir;
    char ***names = user;
    int n = 0;
    while (*names && (*names)[n]) n++;
    *names = SDL_realloc(*names, sizeof **names * (size_t)(n + 2));
    (*names)[n] = SDL_strdup(name), (*names)[n + 1] = NULL;
    return SDL_ENUM_CONTINUE;
}

static int cmp_name(const void *a, const void *b) { return SDL_strcmp(*(char *const *)a, *(char *const *)b); }

static char **list_dir(const char *dir, int *count) {
    char **names = NULL;
    SDL_EnumerateDirectory(dir, list_file, &names);
    *count = 0;
    while (names && names[*count]) (*count)++;
    if (names) SDL_qsort(names, (size_t)*count, sizeof *names, cmp_name);
    return names;
}

static int test_gen(const char *rom_path, const char *root, const char *region, const char *out, const char *ref) {
    RomImage img;
    if (!load_rom(rom_path, &img)) return 1;
    char err[512], recomp_dir[1024];
    SDL_snprintf(recomp_dir, sizeof recomp_dir, "%s/tools/recomp", root);
    Uint64 t0 = SDL_GetTicksNS();
    int ok = recomp_generate(&img, root, recomp_dir, region, out, err, sizeof err);
    Uint64 t1 = SDL_GetTicksNS();
    rom_image_free(&img);
    if (!ok) return printf("gen FAIL: %s\n", err), 1;
    int n_got, n_want;
    char **got = list_dir(out, &n_got), **want = list_dir(ref, &n_want);
    int bad = 0;
    for (int i = 0; i < n_got || i < n_want; i++) {
        if (i >= n_got || i >= n_want || SDL_strcmp(got[i], want[i])) {
            bad = printf("gen FAIL: file lists differ at %s / %s\n", i < n_got ? got[i] : "(none)", i < n_want ? want[i] : "(none)");
            break;
        }
        char a_path[1100], b_path[1100];
        SDL_snprintf(a_path, sizeof a_path, "%s/%s", out, got[i]);
        SDL_snprintf(b_path, sizeof b_path, "%s/%s", ref, want[i]);
        size_t a_size = 0, b_size = 0;
        char *a = SDL_LoadFile(a_path, &a_size), *b = SDL_LoadFile(b_path, &b_size);
        if (!a || !b || a_size != b_size || memcmp(a, b, a_size)) {
            printf("in %s:\n", got[i]);
            if (a && b && !same_text("gen", a, b)) bad = 1;
            else bad = printf("gen FAIL: %s differs (sizes %zu, %zu)\n", got[i], a_size, b_size);
        }
        SDL_free(a), SDL_free(b);
        if (bad) break;
    }
    if (!bad) printf("gen PASS (%d files, %.0f ms)\n", n_got, (double)(t1 - t0) / 1e6);
    for (int i = 0; i < n_got; i++) SDL_free(got[i]);
    for (int i = 0; i < n_want; i++) SDL_free(want[i]);
    SDL_free(got), SDL_free(want);
    return bad != 0;
}

int main(int argc, char **argv) {
    if (argc == 4 && !SDL_strcmp(argv[1], "extract")) return test_extract(argv[2], argv[3]);
    if (argc == 7 && !SDL_strcmp(argv[1], "gen")) return test_gen(argv[2], argv[3], argv[4], argv[5], argv[6]);
    if (argc == 6 && !SDL_strcmp(argv[1], "project")) return test_project(argv[2], argv[3], argv[4], argv[5]);
    printf("usage: gen_test extract <rom.nds> <dsd extraction>\n"
           "       gen_test project <rom.nds> <root> <region> <dump>\n"
           "       gen_test gen <rom.nds> <root> <region> <out dir> <recomp.py output>\n");
    return 2;
}
