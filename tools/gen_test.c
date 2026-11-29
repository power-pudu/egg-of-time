/* Test of the phone's game build steps against the PC's tools, for each version of the game:
 *
 *   gen_test extract <rom.nds> <dsd extraction>  runtime/rom_extract.c against dsd's extraction: every module's
 *                                                address and bytes, and the entry address.
 *
 *   cmake --build build --target gen_test && build/gen_test.exe extract rom/CT.nds extract */
#include <SDL3/SDL.h>
#include <stdio.h>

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

int main(int argc, char **argv) {
    if (argc == 4 && !SDL_strcmp(argv[1], "extract")) return test_extract(argv[2], argv[3]);
    printf("usage: gen_test extract <rom.nds> <dsd extraction>\n");
    return 2;
}
