/* Translation mods: ROM patches in mods/translation applied to the verified ROM before the game is built.
 *
 * Patches are applied in file-name order, each to the result of the one before, so a translation split into several
 * files works and a base patch followed by a fix one applies in that order. IPS, BPS and
 * xdelta 1 (.delta, which xdelta3 cannot read) are decoded here (runtime/rompatch.c). xdelta/VCDIFF patches go
 * through xdelta3, because modern encoders often compress their sections with LZMA, or use VCDIFF features a small
 * decoder would not cover: the bundled program (kit/xdelta3) on PCs, its library built in on Android, where no
 * program can be started. When xdelta3 refuses a patch, runtime/vcdiff.c tries it too: many patches were made from
 * the dump as ndstool repacks it, which it rebuilds (it also stands in for a missing xdelta3, for patches it can
 * decode).
 *
 * The ROM file itself is never changed: rt_rom.data holds the patched copy, while rt_rom.path/save_path stay on
 * rom/CT.nds so saves keep their place. Only release builds apply patches (game_build.c calls this when kit/kit.id
 * exists); a developer build runs its own generated code and ignores them.
 *
 * Patches made for another version of the game (Chrono Trigger DS (Japan), say) cannot be applied to the player's
 * USA or European ROM. With the player's dump of that version in mods/translation too (any name ending in .nds), the
 * patches are applied to it instead, and kit/recomp/retarget.py carries what they changed (text, fonts, graphics) over
 * to the verified ROM; it explains what cannot be carried over (a change to the game's code). The Japanese game holds
 * fewer languages and other fonts, so nothing is carried over to it: only patches made for it apply there.
 *
 * The xdelta3 program and the script work on files, not memory: a ROM a patch changed is written to
 * game/.translation-source.nds for them, and they write game/.translation-target.nds, which is read back. */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "rompatch.h"
#include "rt.h"
#include "translation.h"
#include "vcdiff.h"

#ifdef __ANDROID__
#include "xdelta3.h"
#endif

#ifdef _WIN32
#define XDELTA_NAME "xdelta3.exe"
#define PYTHON_TOOL "kit/python/python.exe"
#else
#define XDELTA_NAME "xdelta3"
#define PYTHON_TOOL "python3" /* from PATH, as for the build (game_build.c) */
#endif

#define PATCH_DIR "mods/translation/"
#define XDELTA_TOOL "kit/xdelta3/" XDELTA_NAME
#define RETARGET_SCRIPT "kit/recomp/retarget.py"

typedef struct PatchList {
    char **names; /* sorted file names */
    int count, cap;
} PatchList;

/* What mods/translation holds: patches, and the ROM of the version they were made for, if not the port's. */
typedef struct Listing {
    PatchList patches, roms;
} Listing;

static int is_patch(const char *name) {
    const char *dot = strrchr(name, '.');
    if (!dot) return 0;
    return !SDL_strcasecmp(dot, ".ips") || !SDL_strcasecmp(dot, ".bps") || !SDL_strcasecmp(dot, ".xdelta") ||
           !SDL_strcasecmp(dot, ".vcdiff") || !SDL_strcasecmp(dot, ".xdelta3") || !SDL_strcasecmp(dot, ".delta");
}

static SDL_EnumerationResult SDLCALL add_file(void *user, const char *dir, const char *name) {
    (void)dir;
    Listing *found = user;
    const char *dot = strrchr(name, '.');
    PatchList *list = is_patch(name) ? &found->patches : dot && !SDL_strcasecmp(dot, ".nds") ? &found->roms : NULL;
    if (!list) return SDL_ENUM_CONTINUE;
    if (list->count == list->cap) {
        int cap = list->cap ? list->cap * 2 : 8;
        char **names = realloc(list->names, (size_t)cap * sizeof *names);
        if (!names) return SDL_ENUM_FAILURE;
        list->names = names, list->cap = cap;
    }
    list->names[list->count] = SDL_strdup(name);
    if (!list->names[list->count]) return SDL_ENUM_FAILURE;
    list->count++;
    return SDL_ENUM_CONTINUE;
}

static void free_list(PatchList *list) {
    for (int i = 0; i < list->count; i++) SDL_free(list->names[i]);
    free(list->names);
    memset(list, 0, sizeof *list);
}

static int compare_names(const void *a, const void *b) {
    const char *const *x = a, *const *y = b;
    int c = SDL_strcasecmp(*x, *y);
    return c ? c : strcmp(*x, *y);
}

#ifndef __ANDROID__
/* The bundled tool when the release has one, else xdelta3 from PATH (a source build). */
static void find_xdelta(char *out, size_t n) {
    snprintf(out, n, "%s%s", rt_install_dir(), XDELTA_TOOL);
    SDL_PathInfo info;
    if (!SDL_GetPathInfo(out, &info)) snprintf(out, n, "%s", XDELTA_NAME);
}
#endif

/* A ROM-sized file read into a malloc'd buffer (the ROM data is malloc'd, so it is replaced with the same). */
static uint8_t *read_file(const char *path, size_t *size) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    long n = ftell(f);
    if (n < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    uint8_t *data = malloc(n ? (size_t)n : 1);
    if (!data || fread(data, 1, (size_t)n, f) != (size_t)n) {
        free(data);
        fclose(f);
        return NULL;
    }
    fclose(f);
    *size = (size_t)n;
    return data;
}

static int write_file(const char *path, const uint8_t *data, size_t size) {
    FILE *f = fopen(path, "wb");
    if (!f) return 0;
    int written = fwrite(data, 1, size, f) == size;
    int closed = fclose(f) == 0;
    return written && closed;
}

/* Runs a patch tool (args[0]); 0 with its output in err when it fails. The scripts (quiet) explain a failure
 * themselves, so err gets only that, and what they print on success goes to the log. */
static int run_tool(const char *const *args, int quiet, char *err, size_t err_size) {
    const char *tool = args[0];
    SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void *)args);
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL);
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
    SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
    SDL_Process *p = SDL_CreateProcessWithProperties(props);
    SDL_DestroyProperties(props);
    if (!p) {
        snprintf(err, err_size, "cannot start %s: %s", tool, SDL_GetError());
        return 0;
    }
    size_t log_size = 0;
    int code = -1;
    char *log = SDL_ReadProcess(p, &log_size, &code);
    SDL_DestroyProcess(p);
    if (code != 0) {
        int n = (int)SDL_min(log_size, (size_t)600);
        while (n > 0 && (log[n - 1] == '\n' || log[n - 1] == '\r')) n--;
        if (quiet && n > 0)
            snprintf(err, err_size, "%.*s", n, log);
        else
            snprintf(err, err_size, "%s failed (exit code %d)%.*s", tool, code, n, log ? log : "");
        SDL_free(log);
        return 0;
    }
    for (size_t at = 0; quiet && log && at < log_size;) {
        size_t n = strcspn(log + at, "\r\n");
        if (n) rt_log("translation: %.*s", (int)n, log + at);
        at += n + 1;
    }
    SDL_free(log);
    return 1;
}

/* The Python that runs the kit's scripts: the kit's on Windows, python3 from PATH elsewhere. */
static void find_python(char *out, size_t n) {
#ifdef _WIN32
    snprintf(out, n, "%s%s", rt_install_dir(), PYTHON_TOOL);
#else
    snprintf(out, n, "%s", PYTHON_TOOL);
#endif
}

/* A ROM being patched: its bytes (malloc'd), and the file that holds them while no patch has changed them. */
typedef struct PatchedRom {
    uint8_t *data;
    size_t size;
    const char *file;
    int dirty;
} PatchedRom;

#ifdef __ANDROID__
/* Applies an xdelta3 patch to rom with xdelta3's decoder; 1 with the result (malloc'd) in *out, else 0 with the
 * reason in why. */
static int xdelta3_apply(const char *path, const uint8_t *patch, size_t patch_size, const PatchedRom *rom,
                         uint8_t **out, size_t *out_size, char *why, size_t why_size) {
    (void)path;
    int ret = ENOSPC;
    for (size_t cap = SDL_max(rom->size * 2, (size_t)64 << 20); ret == ENOSPC && cap <= (size_t)1 << 30;
         cap *= 2) {
        uint8_t *buf = malloc(cap);
        if (!buf) break;
        usize_t got = 0;
        ret = xd3_decode_memory(patch, (usize_t)patch_size, rom->data, (usize_t)rom->size, buf, &got, (usize_t)cap,
                                0);
        if (!ret) {
            *out = buf;
            *out_size = got;
            return 1;
        }
        free(buf);
    }
    snprintf(why, why_size, "xdelta3: %s", ret == ENOSPC ? "the patched ROM is too large" : xd3_strerror(ret));
    return 0;
}
#else
/* Applies an xdelta3 patch (the file at path) to rom with the xdelta3 program; 1 with the result (malloc'd) in
 * *out, else 0 with the reason in why ("cannot start ..." when there is no program). */
static int xdelta3_apply(const char *path, const uint8_t *patch, size_t patch_size, const PatchedRom *rom,
                         uint8_t **out, size_t *out_size, char *why, size_t why_size) {
    (void)patch, (void)patch_size;
    char tool[1024], game_dir[1024], src_tmp[1024], dst_tmp[1024];
    find_xdelta(tool, sizeof tool);
    snprintf(game_dir, sizeof game_dir, "%sgame", rt_data_dir());
    snprintf(src_tmp, sizeof src_tmp, "%s/.translation-source.nds", game_dir);
    snprintf(dst_tmp, sizeof dst_tmp, "%s/.translation-target.nds", game_dir);
    SDL_CreateDirectory(game_dir);
    const char *source = rom->file;
    if (rom->dirty) {
        if (!write_file(src_tmp, rom->data, rom->size)) {
            snprintf(why, why_size, "cannot write %s", src_tmp);
            return 0;
        }
        source = src_tmp;
    }
    SDL_RemovePath(dst_tmp);
    const char *args[] = {tool, "-d", "-f", "-s", source, path, dst_tmp, NULL};
    int ok = run_tool(args, 0, why, why_size);
    *out = ok ? read_file(dst_tmp, out_size) : NULL;
    SDL_RemovePath(dst_tmp);
    if (rom->dirty) SDL_RemovePath(src_tmp);
    if (ok && !*out) snprintf(why, why_size, "the patch tool wrote no usable ROM");
    return *out != NULL;
}
#endif

/* Applies the listed patches to rom in order; 0, or -1 with a message in err. */
static int apply_patches(const char *dir, const PatchList *list, PatchedRom *rom, char *err, size_t err_size) {
    for (int i = 0; i < list->count; i++) {
        char path[1024], why[700];
        snprintf(path, sizeof path, "%s%s", dir, list->names[i]);
        size_t patch_size = 0;
        uint8_t *patch = SDL_LoadFile(path, &patch_size);
        if (!patch) {
            snprintf(err, err_size, "%s: %s", list->names[i], SDL_GetError());
            return -1;
        }
        RomPatchFormat format = rompatch_format(patch, patch_size);
        uint8_t *out = NULL;
        size_t out_size = 0;
        if (format == ROM_PATCH_IPS || format == ROM_PATCH_BPS || format == ROM_PATCH_XDELTA1) {
            int ok = rompatch_apply(format, patch, patch_size, rom->data, rom->size, &out, &out_size, why,
                                    sizeof why);
            SDL_free(patch);
            if (!ok) {
                snprintf(err, err_size, "%s: %s", list->names[i], why);
                return -1;
            }
        } else if (format == ROM_PATCH_XDELTA) {
            int ok = xdelta3_apply(path, patch, patch_size, rom, &out, &out_size, why, sizeof why);
            if (!ok) {
                /* Made from an ndstool-repacked dump, or no xdelta3: runtime/vcdiff.c tries both. */
                char note[600], why2[700];
                ok = vcdiff_apply_rom(patch, patch_size, rom->data, rom->size, &out, &out_size, note, sizeof note,
                                      why2, sizeof why2);
                for (size_t at = 0; ok && note[at];) {
                    size_t n = strcspn(note + at, "\n");
                    rt_log("translation: %.*s", (int)n, note + at);
                    at += n + (note[at + n] != 0);
                }
                if (!ok && !strncmp(why, "cannot start", 12))
                    snprintf(why, sizeof why, "%s", why2); /* no xdelta3: the decoder's reason is the one */
                else if (!ok)
                    rt_log("translation: %s: %s", list->names[i], why2);
            }
            SDL_free(patch);
            if (!ok) {
                snprintf(err, err_size, "%s: %s", list->names[i], why);
                return -1;
            }
            if (out_size < 0x200) {
                free(out);
                snprintf(err, err_size, "%s: the patch tool wrote no usable ROM", list->names[i]);
                return -1;
            }
        } else {
            SDL_free(patch);
            snprintf(err, err_size, "%s: not an IPS, BPS, xdelta or xdelta 1 patch", list->names[i]);
            return -1;
        }
        free(rom->data);
        rom->data = out;
        rom->size = out_size;
        rom->dirty = 1;
        rt_log("translation: applied %s", list->names[i]);
    }
    return 0;
}

#define FOOTER_SIZE 12 /* after the ARM9 program: nitrocode, offset of its build information, offset of its digests */
#define NITROCODE 0xDEC00621u

static uint32_t le32(const uint8_t *p) {
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void put_le32(uint8_t *p, uint32_t v) {
    for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> 8 * i);
}

/* Where the ARM9 program's footer goes, or 0 when the header's program does not fit the ROM. */
static size_t footer_at(const uint8_t *rom, size_t size) {
    uint64_t end = (uint64_t)le32(rom + 0x20) + le32(rom + 0x2C);
    return end >= 0x200 && end + FOOTER_SIZE <= size ? (size_t)end : 0;
}

/* Puts the dump's ARM9 footer back into a patched ROM that lost it: old versions of ndstool drop it when they repack a
 * ROM, so patches made that way do too, and dsd cannot read a ROM without it. The overlay table then starts right
 * after the program, where the footer goes: it moves to the end of the ROM. 0 when out of memory. */
static int restore_footer(PatchedRom *rom, const uint8_t footer[FOOTER_SIZE]) {
    size_t at = footer_at(rom->data, rom->size);
    if (!at || le32(rom->data + at) == NITROCODE) return 1;
    size_t table = le32(rom->data + 0x50), table_size = le32(rom->data + 0x54);
    if (table < at + FOOTER_SIZE && at < table + table_size && table + table_size <= rom->size) {
        size_t moved = (rom->size + 3) & ~(size_t)3;
        uint8_t *data = realloc(rom->data, moved + table_size);
        if (!data) return 0;
        memset(data + rom->size, 0, moved - rom->size);
        memcpy(data + moved, data + table, table_size);
        put_le32(data + 0x50, (uint32_t)moved);
        put_le32(data + 0x80, (uint32_t)(moved + table_size)); /* the ROM's used size */
        rom->data = data;
        rom->size = moved + table_size;
    }
    memcpy(rom->data + at, footer, FOOTER_SIZE);
    rt_log("translation: the patched ROM has no ARM9 footer: restored from your dump");
    return 1;
}

/* Carries the patched other version (rom, made from the dump at original) over to the verified ROM with
 * kit/recomp/retarget.py; its result replaces rt_rom.data. 0, or -1 with a message in err. */
static int retarget(const char *original, const PatchedRom *rom, char *err, size_t err_size) {
    char python[1024], script[1024], game_dir[1024], src_tmp[1024], dst_tmp[1024], why[700];
    find_python(python, sizeof python);
    snprintf(script, sizeof script, "%s%s", rt_install_dir(), RETARGET_SCRIPT);
    snprintf(game_dir, sizeof game_dir, "%sgame", rt_data_dir());
    SDL_CreateDirectory(game_dir);
    snprintf(src_tmp, sizeof src_tmp, "%s/.translation-source.nds", game_dir);
    snprintf(dst_tmp, sizeof dst_tmp, "%s/.translation-target.nds", game_dir);
    if (!write_file(src_tmp, rom->data, rom->size)) {
        snprintf(err, err_size, "cannot write %s", src_tmp);
        return -1;
    }
    SDL_RemovePath(dst_tmp);
    const char *args[] = {python, "-I", script, rt_rom.path, original, src_tmp, dst_tmp, NULL};
    int ok = run_tool(args, 1, why, sizeof why);
    size_t out_size = 0;
    uint8_t *out = ok ? read_file(dst_tmp, &out_size) : NULL;
    SDL_RemovePath(src_tmp);
    SDL_RemovePath(dst_tmp);
    if (!ok || !out) {
        free(out);
        snprintf(err, err_size, "%s", ok ? "the translation could not be carried over" : why);
        return -1;
    }
    free(rt_rom.data);
    rt_rom.data = out;
    rt_rom.size = out_size;
    return 0;
}

int translation_apply(char *err, size_t err_size) {
    char dir[1024];
    snprintf(dir, sizeof dir, "%s%s", rt_data_dir(), PATCH_DIR);
    SDL_PathInfo info;
    if (!SDL_GetPathInfo(dir, &info) || info.type != SDL_PATHTYPE_DIRECTORY) return 0;

    Listing found = {0};
    PatchedRom rom = {rt_rom.data, rt_rom.size, rt_rom.path, 0};
    char original[1024] = "";
    int result = 0;
    if (!SDL_EnumerateDirectory(dir, add_file, &found)) {
        snprintf(err, err_size, "%s: %s", dir, SDL_GetError());
        result = -1;
        goto done;
    }
    if (!found.patches.count) goto done;
    qsort(found.patches.names, (size_t)found.patches.count, sizeof *found.patches.names, compare_names);
    if (found.roms.count > 1) {
        snprintf(err, err_size,
                 "there is more than one ROM (.nds) in mods/translation: keep the one the patches were made for");
        result = -1;
        goto done;
    }
    if (found.roms.count) {
        /* The version the patches were made for: they go to it, and what they change is carried over. */
        snprintf(original, sizeof original, "%s%s", dir, found.roms.names[0]);
        size_t size = 0;
        uint8_t *data = read_file(original, &size);
        if (!data || size < 0x200) {
            free(data);
            snprintf(err, err_size, "%s: cannot read the ROM", found.roms.names[0]);
            result = -1;
            goto done;
        }
        if (!memcmp(data + 0xC, rt_rom.data + 0xC, 4)) {
            free(data); /* the port's own version: the patches go to the verified ROM */
            rt_log("translation: %s is the game's own version, not used", found.roms.names[0]);
            original[0] = 0;
        } else if (RT_JAPAN) {
            free(data);
            snprintf(err, err_size,
                     "%s: a translation made for another version cannot be carried over to the Japanese game. "
                     "Use a USA or European ROM with it, or a patch made for the Japanese ROM.",
                     found.roms.names[0]);
            result = -1;
            goto done;
        } else {
            rom = (PatchedRom){data, size, original, 0};
            rt_log("translation: patching %s (%.4s)", found.roms.names[0], (const char *)data + 0xC);
        }
    }
    uint8_t footer[FOOTER_SIZE] = {0};
    size_t footer_pos = footer_at(rom.data, rom.size);
    if (footer_pos) memcpy(footer, rom.data + footer_pos, FOOTER_SIZE);
    result = apply_patches(dir, &found.patches, &rom, err, err_size);
    if (!result && le32(footer) == NITROCODE && !restore_footer(&rom, footer)) {
        snprintf(err, err_size, "out of memory");
        result = -1;
    }
    if (original[0]) {
        if (!result) result = retarget(original, &rom, err, err_size);
        free(rom.data);
    } else {
        rt_rom.data = rom.data;
        rt_rom.size = rom.size;
        if (result && strstr(err, "another ROM") && !RT_JAPAN) {
            size_t n = strlen(err);
            snprintf(err + n, err_size - n,
                     "\n\nIf the patches were made for another version of the game (Japan), put your dump of that "
                     "version in mods/translation too (a .nds file).");
        }
    }
    if (!result) result = 1;
done:
    free_list(&found.patches);
    free_list(&found.roms);
    return result;
}
