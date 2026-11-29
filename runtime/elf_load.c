/* The game library's loader on Android (elf_load.h).
 *
 * The file is read whole. Its PT_LOAD segments are copied into one anonymous read-write mapping, at their
 * addresses relative to its start. Then the dynamic relocations are applied (DT_REL/DT_RELA and DT_JMPREL):
 * - ARM: R_ARM_ABS32 (the word plus the symbol), R_ARM_RELATIVE (plus the load address), R_ARM_GLOB_DAT and
 *   R_ARM_JUMP_SLOT (the symbol);
 * - AArch64: the same four, with explicit addends (R_AARCH64_ABS64, _RELATIVE, _GLOB_DAT, _JUMP_SLOT).
 * Any other kind refuses the library. Last, each page gets its segments' permissions (a page two segments share
 * gets both), and the instruction cache is flushed over the code. The symbols are looked up in its .dynsym
 * section, found through the section headers. */
#include <SDL3/SDL.h>

#include "elf_load.h"

#ifdef __ANDROID__
#include <elf.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#ifdef __aarch64__
typedef Elf64_Ehdr Ehdr;
typedef Elf64_Phdr Phdr;
typedef Elf64_Shdr Shdr;
typedef Elf64_Dyn Dyn;
typedef Elf64_Sym Sym;
typedef Elf64_Rela Rel;
#define R_SYM ELF64_R_SYM
#define R_TYPE ELF64_R_TYPE
#define MACHINE EM_AARCH64
#define CLASS ELFCLASS64
#define REL_TAG DT_RELA
#define RELSZ_TAG DT_RELASZ
#else
typedef Elf32_Ehdr Ehdr;
typedef Elf32_Phdr Phdr;
typedef Elf32_Shdr Shdr;
typedef Elf32_Dyn Dyn;
typedef Elf32_Sym Sym;
typedef Elf32_Rel Rel;
#define R_SYM ELF32_R_SYM
#define R_TYPE ELF32_R_TYPE
#define MACHINE EM_ARM
#define CLASS ELFCLASS32
#define REL_TAG DT_REL
#define RELSZ_TAG DT_RELSZ
#endif

struct ElfLib {
    uint8_t *map;   /* the mapping */
    size_t size;
    uintptr_t base; /* load address: map - lowest segment address */
    const Sym *syms;
    size_t sym_count;
    const char *strs;
    uint8_t *file;  /* kept for the symbols */
};

static ElfLib *refuse(ElfLib *lib, char *err, size_t n, const char *fmt, const char *what, long num) {
    SDL_snprintf(err, n, fmt, what, num);
    if (lib) {
        if (lib->map) munmap(lib->map, lib->size);
        SDL_free(lib->file);
        SDL_free(lib);
    }
    return NULL;
}

static int relocate(ElfLib *lib, const Rel *rels, size_t count, void *(*resolve)(const char *), char *err, size_t n) {
    for (size_t i = 0; i < count; i++) {
        const Rel *r = &rels[i];
        uintptr_t *where = (uintptr_t *)(lib->base + r->r_offset);
        if ((uint8_t *)where < lib->map || (uint8_t *)where + sizeof *where > lib->map + lib->size) {
            SDL_snprintf(err, n, "a relocation outside the library");
            return 0;
        }
        unsigned type = (unsigned)R_TYPE(r->r_info), sym = (unsigned)R_SYM(r->r_info);
        uintptr_t s = 0;
        if (sym) {
            if (sym >= lib->sym_count) {
                SDL_snprintf(err, n, "a relocation's symbol %u is out of range", sym);
                return 0;
            }
            const Sym *y = &lib->syms[sym];
            if (y->st_shndx != SHN_UNDEF) {
                s = lib->base + y->st_value;
            } else {
                const char *name = lib->strs + y->st_name;
                s = (uintptr_t)resolve(name);
                if (!s && ELF32_ST_BIND(y->st_info) != STB_WEAK) {
                    SDL_snprintf(err, n, "the runtime has no %s", name);
                    return 0;
                }
            }
        }
#ifdef __aarch64__
        switch (type) {
        case R_AARCH64_NONE: break;
        case R_AARCH64_RELATIVE: *where = lib->base + (uintptr_t)r->r_addend; break;
        case R_AARCH64_ABS64:
        case R_AARCH64_GLOB_DAT:
        case R_AARCH64_JUMP_SLOT: *where = s + (uintptr_t)r->r_addend; break;
        default: SDL_snprintf(err, n, "unknown relocation kind %u", type); return 0;
        }
#else
        switch (type) {
        case R_ARM_NONE: break;
        case R_ARM_RELATIVE: *where += lib->base; break;
        case R_ARM_ABS32: *where += s; break;
        case R_ARM_GLOB_DAT:
        case R_ARM_JUMP_SLOT: *where = s; break;
        default: SDL_snprintf(err, n, "unknown relocation kind %u", type); return 0;
        }
#endif
    }
    return 1;
}

ElfLib *elf_load(const char *path, void *(*resolve)(const char *name), char *err, size_t n) {
    ElfLib *lib = SDL_calloc(1, sizeof *lib);
    if (!lib) return refuse(NULL, err, n, "out of memory%s", "", 0);
    size_t size = 0;
    lib->file = SDL_LoadFile(path, &size);
    if (!lib->file) return refuse(lib, err, n, "cannot read %s", path, 0);
    const Ehdr *eh = (const Ehdr *)lib->file;
    if (size < sizeof *eh || memcmp(eh->e_ident, ELFMAG, SELFMAG) || eh->e_ident[EI_CLASS] != CLASS ||
        eh->e_machine != MACHINE || eh->e_type != ET_DYN || eh->e_phoff + (size_t)eh->e_phnum * sizeof(Phdr) > size ||
        eh->e_shoff + (size_t)eh->e_shnum * sizeof(Shdr) > size)
        return refuse(lib, err, n, "%s is not a shared library for this phone", path, 0);
    const Phdr *ph = (const Phdr *)(lib->file + eh->e_phoff);
    uintptr_t page = (uintptr_t)sysconf(_SC_PAGESIZE), lo = UINTPTR_MAX, hi = 0;
    for (int i = 0; i < eh->e_phnum; i++) {
        if (ph[i].p_type != PT_LOAD) continue;
        if (ph[i].p_offset + ph[i].p_filesz > size || ph[i].p_filesz > ph[i].p_memsz)
            return refuse(lib, err, n, "%s: a segment outside the file", path, 0);
        if (ph[i].p_vaddr < lo) lo = ph[i].p_vaddr;
        if (ph[i].p_vaddr + ph[i].p_memsz > hi) hi = ph[i].p_vaddr + ph[i].p_memsz;
    }
    if (lo >= hi) return refuse(lib, err, n, "%s has no segments", path, 0);
    lo &= ~(page - 1), hi = (hi + page - 1) & ~(page - 1);
    lib->size = hi - lo;
    void *map = mmap(NULL, lib->size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (map == MAP_FAILED) return refuse(lib, err, n, "out of memory loading %s", path, 0);
    lib->map = map, lib->base = (uintptr_t)map - lo;
    const Dyn *dyn = NULL;
    for (int i = 0; i < eh->e_phnum; i++) {
        if (ph[i].p_type == PT_LOAD) memcpy((void *)(lib->base + ph[i].p_vaddr), lib->file + ph[i].p_offset, ph[i].p_filesz);
        if (ph[i].p_type == PT_DYNAMIC) dyn = (const Dyn *)(lib->base + ph[i].p_vaddr);
    }
    if (!dyn) return refuse(lib, err, n, "%s has no dynamic section", path, 0);
    /* the symbols, through the section headers */
    const Shdr *sh = (const Shdr *)(lib->file + eh->e_shoff);
    for (int i = 0; i < eh->e_shnum; i++) {
        if (sh[i].sh_type != SHT_DYNSYM || sh[i].sh_link >= eh->e_shnum) continue;
        const Shdr *str = &sh[sh[i].sh_link];
        if (sh[i].sh_offset + sh[i].sh_size > size || str->sh_offset + str->sh_size > size) break;
        lib->syms = (const Sym *)(lib->file + sh[i].sh_offset), lib->sym_count = sh[i].sh_size / sizeof(Sym);
        lib->strs = (const char *)(lib->file + str->sh_offset);
    }
    if (!lib->syms) return refuse(lib, err, n, "%s has no symbol table", path, 0);
    uintptr_t rel = 0, relsz = 0, jmprel = 0, pltsz = 0;
    for (const Dyn *d = dyn; d->d_tag != DT_NULL; d++) {
        if (d->d_tag == REL_TAG) rel = d->d_un.d_ptr;
        else if (d->d_tag == RELSZ_TAG) relsz = d->d_un.d_val;
        else if (d->d_tag == DT_JMPREL) jmprel = d->d_un.d_ptr;
        else if (d->d_tag == DT_PLTRELSZ) pltsz = d->d_un.d_val;
        else if (d->d_tag == (REL_TAG == DT_REL ? DT_RELA : DT_REL)) return refuse(lib, err, n, "%s: relocations of the other kind", path, 0);
        else if (d->d_tag == DT_INIT || d->d_tag == DT_INIT_ARRAY) return refuse(lib, err, n, "%s has initialisers", path, 0);
    }
    char why[256];
    if ((rel && !relocate(lib, (const Rel *)(lib->base + rel), relsz / sizeof(Rel), resolve, why, sizeof why)) ||
        (jmprel && !relocate(lib, (const Rel *)(lib->base + jmprel), pltsz / sizeof(Rel), resolve, why, sizeof why)))
        return refuse(lib, err, n, "%s", why, 0);
    /* each page's permissions: those of every segment on it */
    size_t pages = lib->size / page;
    uint8_t *prot = SDL_calloc(pages ? pages : 1, 1);
    if (!prot) return refuse(lib, err, n, "out of memory%s", "", 0);
    uintptr_t code_lo = UINTPTR_MAX, code_hi = 0;
    for (int i = 0; i < eh->e_phnum; i++) {
        if (ph[i].p_type != PT_LOAD) continue;
        int p = (ph[i].p_flags & PF_R ? PROT_READ : 0) | (ph[i].p_flags & PF_W ? PROT_WRITE : 0) | (ph[i].p_flags & PF_X ? PROT_EXEC : 0);
        uintptr_t a = (ph[i].p_vaddr - lo) / page, b = (ph[i].p_vaddr + ph[i].p_memsz - lo + page - 1) / page;
        for (uintptr_t k = a; k < b && k < pages; k++) prot[k] |= (uint8_t)p;
        if (ph[i].p_flags & PF_X) {
            if (lib->base + ph[i].p_vaddr < code_lo) code_lo = lib->base + ph[i].p_vaddr;
            if (lib->base + ph[i].p_vaddr + ph[i].p_memsz > code_hi) code_hi = lib->base + ph[i].p_vaddr + ph[i].p_memsz;
        }
    }
    int ok = 1;
    for (size_t k = 0; k < pages && ok;) {
        size_t e = k + 1;
        while (e < pages && prot[e] == prot[k]) e++;
        ok = mprotect(lib->map + k * page, (e - k) * page, prot[k]) == 0;
        k = e;
    }
    SDL_free(prot);
    if (!ok) return refuse(lib, err, n, "cannot make %s's code executable", path, 0);
    if (code_lo < code_hi) __builtin___clear_cache((char *)code_lo, (char *)code_hi);
    return lib;
}

void *elf_symbol(const ElfLib *lib, const char *name) {
    for (size_t i = 1; i < lib->sym_count; i++) {
        const Sym *y = &lib->syms[i];
        if (y->st_shndx != SHN_UNDEF && !SDL_strcmp(lib->strs + y->st_name, name)) return (void *)(lib->base + y->st_value);
    }
    return NULL;
}

#else /* not Android: the system's loader is used */

ElfLib *elf_load(const char *path, void *(*resolve)(const char *name), char *err, size_t err_size) {
    (void)path, (void)resolve;
    SDL_snprintf(err, err_size, "elf_load is for Android");
    return NULL;
}

void *elf_symbol(const ElfLib *lib, const char *name) {
    (void)lib, (void)name;
    return NULL;
}

#endif
