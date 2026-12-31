#ifndef MINIMALOS_SLIB_H
#define MINIMALOS_SLIB_H

/*
 * Shared libraries (.slib).
 *
 * Using one takes its header and nothing else:
 *
 *     #include <slib/image.h>
 *     image_t* picture = image_load("0:/users/me/cat.jpg", NULL);
 *
 * The library, 0:/programs/libraries/image.slib, is loaded when the first of
 * its functions is called. A program that never calls one never loads it. If
 * the library is missing, the call prints why and ends the program; ask first
 * if the program can do without:
 *
 *     if (MOS_SLIB_READY(image)) ...
 *     else puts(mos_slib_error());
 *
 * Without a header, by name (plug-ins):
 *
 *     mos_slib_t* lib = mos_slib_open("0:/users/me/plugin.slib");
 *     int (*start)(void) = lib ? (int (*)(void))mos_slib_symbol(lib, "start") : NULL;
 *
 * A name without a folder is looked for in the program's working folder and
 * then in 0:/programs/libraries. Opening a library twice gives the same one.
 * Libraries stay loaded until the program ends.
 *
 * Making one: docs/libraries.md.
 */

#include <stddef.h>
#include <stdint.h>
#include "minimalos.h"
#include "vm.h"

#define MOS_SLIB_FOLDER "0:/programs/libraries"
#define MOS_SLIB_MAX    32

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    char name[64];              /* "image" */
    uint8_t* base;              /* where it is in memory */
    size_t size;
    const uint8_t* symbols;     /* its ELF symbol table, names and hash table */
    const char* names;
    size_t names_size;
    uint32_t symbol_count;
} mos_slib_t;

#define MOS_SLIB_WEAK __attribute__((weak, noinline))

/* In a library's header, after its functions: one line for each of them.
 * The function then exists in every program that uses it, as a jump to the
 * library. While the library itself is built the line does nothing. */
#define MOS_SLIB_IMPORT(library, function) MOS_SLIB_IMPORT_(library, function, MOS_SLIB_SELF)
#ifndef MOS_SLIB_SELF
#define MOS_SLIB_SELF /* build.sh and msdk set it to the library being built */
#endif
#define MOS_SLIB_IMPORT_(library, function, self) MOS_SLIB_IMPORT__(library, function, self)
#define MOS_SLIB_IMPORT__(library, function, self)                                         \
    __asm__(".ifnc " #library "," #self "\n"                                               \
            ".pushsection .text.slib." #function ",\"axG\",@progbits,slib." #function ",comdat\n" \
            ".weak " #function "\n.type " #function ",@function\n" #function ":\n"         \
            "jmp *.Lslib_go_" #function "(%rip)\n"                                          \
            ".Lslib_find_" #function ":\n"                                                  \
            "leaq .Lslib_go_" #function "(%rip), %r11\njmp mos_slib_enter\n"               \
            ".size " #function ", .-" #function "\n.popsection\n"                           \
            ".pushsection .data.slib." #function ",\"awG\",@progbits,slib." #function ",comdat\n" \
            ".balign 8\n.Lslib_go_" #function ": .quad .Lslib_find_" #function "\n"         \
            ".asciz \"" #library "\"\n.asciz \"" #function "\"\n.popsection\n"              \
            ".endif\n")

/* ------------------------------------------------------------- the loader */

typedef struct { uint8_t ident[16]; uint16_t type, machine; uint32_t version; uint64_t entry, phoff, shoff;
                 uint32_t flags; uint16_t ehsize, phentsize, phnum, shentsize, shnum, shstrndx; } mos_slib_ehdr_t;
typedef struct { uint32_t type, flags; uint64_t offset, vaddr, paddr, filesz, memsz, align; } mos_slib_phdr_t;
typedef struct { uint32_t name; uint8_t info, other; uint16_t shndx; uint64_t value, size; } mos_slib_sym_t;
typedef struct { uint64_t offset, info; int64_t addend; } mos_slib_rela_t;

mos_slib_t mos_slib_all[MOS_SLIB_MAX] __attribute__((weak));
int mos_slib_count __attribute__((weak));
int mos_slib_busy __attribute__((weak));
char mos_slib_message[200] __attribute__((weak));

/* Why the last mos_slib_open(), MOS_SLIB_READY() or mos_slib_symbol() failed. */
static inline const char* mos_slib_error(void) { return mos_slib_message; }

static inline int mos_slib_same_(const char* a, const char* b) {
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}
static inline void mos_slib_fail_(const char* a, const char* b, const char* c) {
    const char* part[3] = { a, b, c };
    size_t n = 0;
    for (int i = 0; i < 3; i++)
        for (const char* s = part[i]; *s && n + 1 < sizeof mos_slib_message; s++) mos_slib_message[n++] = *s;
    mos_slib_message[n] = 0;
}
static inline int mos_slib_read_(long fd, uint64_t at, void* to, size_t size) {
    size_t got = 0;
    if (mos_seek(fd, (long)at) < 0) return 0;
    while (got < size) {
        long n = mos_read(fd, (uint8_t*)to + got, size - got);
        if (n <= 0) return 0;
        got += (size_t)n;
    }
    return 1;
}
/* [at, at + size) lies in [0, limit) */
static inline int mos_slib_in_(uint64_t at, uint64_t size, uint64_t limit) { return at <= limit && size <= limit - at; }

/* Puts the library.elf at `start` (of `length` bytes) of an open file into
 * memory. Everything the file says is checked: a damaged library is refused. */
MOS_SLIB_WEAK const char* mos_slib_map_(mos_slib_t* lib, long fd, uint64_t start, uint64_t length) {
    static const char damaged[] = "it is damaged";
    mos_slib_ehdr_t eh;
    mos_slib_phdr_t ph[16];
    uint64_t end = 0, dynamic = 0, dynamic_size = 0;
    uint64_t rela = 0, rela_size = 0, jmprel = 0, jmprel_size = 0, symtab = 0, strtab = 0, strsz = 0, hash = 0, init = 0, init_size = 0;
    const mos_slib_sym_t* sym;
    const char* wrong = damaged;
    uint32_t count;
    uint8_t* base;
    long why = 0;
    if (length < sizeof eh || !mos_slib_read_(fd, start, &eh, sizeof eh)) return damaged;
    if (eh.ident[0] != 0x7F || eh.ident[1] != 'E' || eh.ident[2] != 'L' || eh.ident[3] != 'F' || eh.ident[4] != 2) return damaged;
    if (eh.type != 3 || eh.machine != 62) return "it is not made for this computer";
    if (eh.phentsize != sizeof ph[0] || !eh.phnum || eh.phnum > 16 || !mos_slib_in_(eh.phoff, eh.phnum * sizeof ph[0], length) ||
        !mos_slib_read_(fd, start + eh.phoff, ph, eh.phnum * sizeof ph[0])) return damaged;
    for (int i = 0; i < eh.phnum; i++) {
        if (ph[i].type == 7 && ph[i].memsz) return "it uses thread-local variables";
        if (ph[i].type == 2) { dynamic = ph[i].vaddr; dynamic_size = ph[i].memsz; }
        if (ph[i].type != 1) continue;
        if (ph[i].filesz > ph[i].memsz || !mos_slib_in_(ph[i].offset, ph[i].filesz, length) || !mos_slib_in_(ph[i].vaddr, ph[i].memsz, 1ull << 30)) return damaged;
        if (ph[i].vaddr + ph[i].memsz > end) end = ph[i].vaddr + ph[i].memsz;
    }
    if (!end || !dynamic) return "it was made with an older SDK. Build it again";
    if ((dynamic & 7) || !mos_slib_in_(dynamic, dynamic_size, end)) return damaged;

    base = (uint8_t*)mos_vm_map_ex(NULL, end, MOS_VM_PROT_RW, 0, &why);
    if (!base) return "there is not enough memory";
    for (int i = 0; i < eh.phnum; i++)
        if (ph[i].type == 1 && ph[i].filesz && !mos_slib_read_(fd, start + ph[i].offset, base + ph[i].vaddr, ph[i].filesz)) goto bad;
    for (uint64_t at = 0; at + 16 <= dynamic_size; at += 16) {
        const uint64_t* d = (const uint64_t*)(const void*)(base + dynamic + at);
        if (!d[0]) break;
        switch (d[0]) {
        case 1: wrong = "it needs another library file"; goto bad;
        case 2: jmprel_size = d[1]; break;
        case 4: hash = d[1]; break;
        case 5: strtab = d[1]; break;
        case 6: symtab = d[1]; break;
        case 7: rela = d[1]; break;
        case 8: rela_size = d[1]; break;
        case 10: strsz = d[1]; break;
        case 23: jmprel = d[1]; break;
        case 25: init = d[1]; break;
        case 27: init_size = d[1]; break;
        }
    }
    if (((symtab | rela | jmprel | init) & 7) || (hash & 3) || !hash || !mos_slib_in_(hash, 8, end) || !mos_slib_in_(strtab, strsz, end) || !strsz || base[strtab + strsz - 1]) goto bad;
    count = ((const uint32_t*)(const void*)(base + hash))[1];
    if (!mos_slib_in_(symtab, count * sizeof(mos_slib_sym_t), end)) goto bad;
    sym = (const mos_slib_sym_t*)(const void*)(base + symtab);

    /* The addresses in it, now that it is known where it is. */
    for (int table = 0; table < 2; table++) {
        uint64_t at = table ? jmprel : rela, size = table ? jmprel_size : rela_size;
        if (!mos_slib_in_(at, size, end)) goto bad;
        const mos_slib_rela_t* r = (const mos_slib_rela_t*)(const void*)(base + at);
        for (uint64_t i = 0; i < size / sizeof *r; i++) {
            uint32_t type = (uint32_t)r[i].info, s = (uint32_t)(r[i].info >> 32);
            uint64_t value = (uint64_t)(uintptr_t)base;
            if (!type) continue;
            if (!mos_slib_in_(r[i].offset, 8, end)) goto bad;
            if (type != 8) {                                     /* 8: relative; 1, 6, 7: the address of a symbol */
                if ((type != 1 && type != 6 && type != 7) || s >= count) goto bad;
                if (!sym[s].shndx) {
                    if (sym[s].info >> 4 != 2) { wrong = "a function it needs is missing in it"; goto bad; }
                    value = 0;
                } else value += sym[s].value;
            }
            if (type == 8 || type == 1) value += (uint64_t)r[i].addend;
            for (int b = 0; b < 8; b++) base[r[i].offset + (unsigned)b] = (uint8_t)(value >> (8 * b));
        }
    }
    if (!mos_slib_in_(init, init_size, end)) goto bad;
    /* Code can run but not change, constants can be read, the rest stays writable. */
    for (int i = 0; i < eh.phnum; i++) {
        uint64_t from = ph[i].vaddr & ~4095ull, to = (ph[i].vaddr + ph[i].memsz + 4095ull) & ~4095ull;
        if (ph[i].type != 1 || !ph[i].memsz || (ph[i].flags & 2)) continue;
        for (int k = 0; k < eh.phnum; k++)
            if (ph[k].type == 1 && (ph[k].flags & 2) && ph[k].vaddr < to && ph[k].vaddr + ph[k].memsz > from) goto bad;
        if (mos_vm_protect(base + from, to - from, ph[i].flags & 1 ? MOS_VM_PROT_RX : MOS_VM_PROT_READ) < 0) goto bad;
    }
    lib->base = base; lib->size = end;
    lib->symbols = base + symtab; lib->symbol_count = count;
    lib->names = (const char*)base + strtab; lib->names_size = strsz;
    for (uint64_t i = 0; i < init_size / 8; i++) {
        uint64_t f = ((const uint64_t*)(const void*)(base + init))[i];
        if (f >= (uint64_t)(uintptr_t)base && f < (uint64_t)(uintptr_t)base + end) ((void (*)(void))(uintptr_t)f)();
    }
    return NULL;
bad:
    mos_vm_unmap(base, end);
    return wrong;
}

/* The address of a function or variable of a library, or NULL. */
MOS_SLIB_WEAK void* mos_slib_symbol(const mos_slib_t* lib, const char* name) {
    const mos_slib_sym_t* sym = (const mos_slib_sym_t*)(const void*)lib->symbols;
    for (uint32_t i = 1; i < lib->symbol_count; i++)
        if (sym[i].shndx && sym[i].name < lib->names_size && sym[i].value < lib->size && mos_slib_same_(lib->names + sym[i].name, name)) return lib->base + sym[i].value;
    mos_slib_fail_(lib->name, ".slib has no ", name);
    return NULL;
}

/* Loads a library: a name ("image") or a path to a .slib. NULL if that fails;
 * mos_slib_error() says why. */
MOS_SLIB_WEAK mos_slib_t* mos_slib_open(const char* what) {
    char path[320], name[64];
    const char* wrong = "it is not a library";
    size_t n = 0, from = 0, end;
    uint64_t file;
    long fd = -1;
    int folder = 0;
    mos_slib_t* lib = NULL;
    struct { char magic[9]; uint32_t version, count; } __attribute__((packed)) head;
    struct { char name[64]; uint32_t offset, size; } entry;

    while (what[n]) { if (what[n] == '/' || what[n] == ':') { folder = 1; from = n + 1; } n++; }
    end = n;
    if (n - from > 5 && mos_slib_same_(what + n - 5, ".slib")) end = n - 5;
    if (end == from || end - from >= sizeof name || n > 240) { mos_slib_fail_("not the name of a library: ", what, ""); return NULL; }
    for (size_t i = from; i < end; i++) name[i - from] = what[i];
    name[end - from] = 0;

    while (__atomic_exchange_n(&mos_slib_busy, 1, __ATOMIC_ACQUIRE)) mos_sleep(1);
    for (int i = 0; i < mos_slib_count; i++) if (mos_slib_same_(mos_slib_all[i].name, name)) { lib = &mos_slib_all[i]; goto done; }
    if (mos_slib_count == MOS_SLIB_MAX) { mos_slib_fail_("too many libraries: ", name, ""); goto done; }

    for (int place = folder; place < 3 && fd <= 0; place++) {     /* the working folder, the path, the system's */
        const char* parts[3] = { place == 2 ? MOS_SLIB_FOLDER "/" : "", place == 1 ? what : name, end != n && place == 1 ? "" : ".slib" };
        if (place == 1 && !folder) continue;
        if (place == 2 && folder) break;
        size_t o = 0;
        for (int p = 0; p < 3; p++) for (const char* s = parts[p]; *s && o + 1 < sizeof path; s++) path[o++] = *s;
        path[o] = 0;
        if (mos_exists(path) == 1 && mos_is_dir(path) != 1) fd = mos_open(path, SYS_O_RDONLY);
    }
    if (fd <= 0) { mos_slib_fail_("the library ", name, ".slib is not on this drive"); goto done; }

    file = (uint64_t)mos_size(fd);
    if (file < (1ull << 40) && mos_slib_read_(fd, 0, &head, sizeof head) && !__builtin_memcmp(head.magic, "MINISLIB1", 9) && head.version == 1 && head.count <= 4096) {
        wrong = "it is damaged";
        for (uint32_t i = 0; i < head.count; i++) {
            if (!mos_slib_read_(fd, sizeof head + i * sizeof entry, &entry, sizeof entry)) break;
            if (__builtin_memcmp(entry.name, "library.elf", 12)) continue;
            if (!mos_slib_in_(entry.offset, entry.size, file)) break;
            mos_slib_t* fresh = &mos_slib_all[mos_slib_count];
            for (size_t k = 0; k < sizeof name; k++) { fresh->name[k] = name[k]; if (!name[k]) break; }
            if (!(wrong = mos_slib_map_(fresh, fd, entry.offset, entry.size))) { lib = fresh; mos_slib_count++; }
            break;
        }
    }
    mos_close(fd);
    if (!lib) {
        char start[90];
        size_t o = 0;
        for (const char* s = name; *s && o < 63; s++) start[o++] = *s;
        for (const char* s = ".slib can't be used: "; *s; s++) start[o++] = *s;
        start[o] = 0;
        mos_slib_fail_(start, wrong, "");
    }
done:
    __atomic_store_n(&mos_slib_busy, 0, __ATOMIC_RELEASE);
    return lib;
}

/* 1 when the library is there and loaded. */
#define MOS_SLIB_READY(library) (mos_slib_open(#library) != NULL)

/* First call of an imported function: finds it, and has later calls jump
 * straight to it. `slot` is where the import keeps the address, followed by
 * the library's and the function's name. */
__attribute__((weak, noinline, used)) void* mos_slib_find(void** slot) {
    const char* library = (const char*)(slot + 1);
    const char* function = library;
    while (*function++) {}
    mos_slib_t* lib = mos_slib_open(library);
    void* f = lib ? mos_slib_symbol(lib, function) : NULL;
    if (!f) {
        static const char end[] = "\n";
        const char* m = mos_slib_message;
        size_t n = 0;
        while (m[n]) n++;
        mos_write(m, n);
        mos_write(end, 1);
        mos_exit(127);
    }
    __atomic_store_n(slot, f, __ATOMIC_RELEASE);
    return f;
}
/* The arguments of the call are kept while mos_slib_find() runs. */
__asm__(".pushsection .text.mos_slib_enter,\"axG\",@progbits,mos_slib_enter,comdat\n"
        ".weak mos_slib_enter\n.type mos_slib_enter,@function\nmos_slib_enter:\n"
        "pushq %rdi\npushq %rsi\npushq %rdx\npushq %rcx\npushq %r8\npushq %r9\npushq %rax\n"
        "subq $128, %rsp\n"
        "movups %xmm0, (%rsp)\nmovups %xmm1, 16(%rsp)\nmovups %xmm2, 32(%rsp)\nmovups %xmm3, 48(%rsp)\n"
        "movups %xmm4, 64(%rsp)\nmovups %xmm5, 80(%rsp)\nmovups %xmm6, 96(%rsp)\nmovups %xmm7, 112(%rsp)\n"
        "movq %r11, %rdi\ncall mos_slib_find\nmovq %rax, %r11\n"
        "movups (%rsp), %xmm0\nmovups 16(%rsp), %xmm1\nmovups 32(%rsp), %xmm2\nmovups 48(%rsp), %xmm3\n"
        "movups 64(%rsp), %xmm4\nmovups 80(%rsp), %xmm5\nmovups 96(%rsp), %xmm6\nmovups 112(%rsp), %xmm7\n"
        "addq $128, %rsp\n"
        "popq %rax\npopq %r9\npopq %r8\npopq %rcx\npopq %rdx\npopq %rsi\npopq %rdi\n"
        "jmp *%r11\n.size mos_slib_enter, .-mos_slib_enter\n.popsection\n");

#ifdef __cplusplus
}
#endif

#endif
