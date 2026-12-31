/* What the SDK's libraries need from the system: memory, files, time. With
 * SLIB_HOST they are built for Linux instead (libraries/tests). */
#ifndef SLIB_COMMON_OS_H
#define SLIB_COMMON_OS_H
#include <stddef.h>
#include <stdint.h>

#ifdef SLIB_HOST
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>
#include <time.h>
#else
#include "minimalos.h"
#include "string.h"
#include "stdlib.h"
#endif

/* Sets *error (which may be NULL) and gives NULL or 0. */
#define FAIL(why)  do { if (error) *error = (why); return 0; } while (0)
#define UNUSED __attribute__((unused))

UNUSED static const char NO_MEMORY[] = "There is not enough memory.";
UNUSED static const char NO_FILE[] = "The file could not be opened.";
UNUSED static const char NOT_WRITTEN[] = "The file could not be written. The folder may be missing or the disk full.";

typedef struct { long fd; void* f; } os_file;

#ifdef SLIB_HOST
UNUSED static int os_open(os_file* f, const char* path) { struct stat s; f->f = !stat(path, &s) && S_ISREG(s.st_mode) ? fopen(path, "rb") : NULL; return f->f != NULL; }
UNUSED static int os_create(os_file* f, const char* path) { f->f = fopen(path, "wb"); return f->f != NULL; }
UNUSED static uint64_t os_size(os_file* f) { struct stat s; fstat(fileno((FILE*)f->f), &s); return (uint64_t)s.st_size; }
UNUSED static int os_read(os_file* f, uint64_t at, void* to, size_t n) { return !fseek((FILE*)f->f, (long)at, SEEK_SET) && fread(to, 1, n, (FILE*)f->f) == n; }
UNUSED static int os_write(os_file* f, const void* from, size_t n) { return fwrite(from, 1, n, (FILE*)f->f) == n; }
UNUSED static int os_close(os_file* f) { return !fclose((FILE*)f->f); }
UNUSED static void os_delete(const char* path) { remove(path); }
UNUSED static int os_rename(const char* a, const char* b) { return !rename(a, b); }
UNUSED static int os_is_folder(const char* path) { struct stat s; return !stat(path, &s) && S_ISDIR(s.st_mode); }
UNUSED static void os_make_folder(const char* path) { mkdir(path, 0777); }
UNUSED static int64_t os_modified(const char* path) { struct stat s; return stat(path, &s) ? 0 : (int64_t)s.st_mtime; }
/* Calls `each` with every name in a folder, until it gives 0. */
UNUSED static int os_list(const char* path, int (*each)(void*, const char*), void* data) {
    DIR* d = opendir(path);
    struct dirent* e;
    int ok = d != NULL;
    while (ok && (e = readdir(d))) if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) ok = each(data, e->d_name);
    if (d) closedir(d);
    return ok;
}
#else
UNUSED static int os_open(os_file* f, const char* path) {
    f->fd = mos_exists(path) == 1 && mos_is_dir(path) != 1 ? mos_open(path, SYS_O_RDONLY) : -1;
    return f->fd > 0;
}
UNUSED static int os_create(os_file* f, const char* path) {
    if (mos_is_dir(path) == 1) return 0;
    if (mos_exists(path) == 1) mos_delete(path);
    f->fd = mos_create(path, "binary", "bin") >= 0 ? mos_open(path, SYS_O_RDWR) : -1;
    return f->fd > 0;
}
UNUSED static uint64_t os_size(os_file* f) { long n = mos_size(f->fd); return n < 0 ? 0 : (uint64_t)n; }
UNUSED static int os_read(os_file* f, uint64_t at, void* to, size_t n) {
    size_t got = 0;
    if (mos_seek(f->fd, (long)at) < 0) return 0;
    while (got < n) {
        long r = mos_read(f->fd, (uint8_t*)to + got, n - got);
        if (r <= 0) return 0;
        got += (size_t)r;
    }
    return 1;
}
UNUSED static int os_write(os_file* f, const void* from, size_t n) {
    size_t done = 0;
    while (done < n) {
        long r = mos_fwrite(f->fd, (const uint8_t*)from + done, n - done);
        if (r <= 0) return 0;
        done += (size_t)r;
    }
    return 1;
}
UNUSED static int os_close(os_file* f) { return mos_close(f->fd) >= 0; }
UNUSED static void os_delete(const char* path) { mos_delete(path); }
UNUSED static int os_rename(const char* a, const char* b) { return mos_rename(a, b) == 0; }
UNUSED static int os_is_folder(const char* path) { return mos_is_dir(path) == 1; }
UNUSED static void os_make_folder(const char* path) { mos_mkdir(path); }
UNUSED static int64_t os_modified(const char* path) { syscall_stat_t s; return mos_stat(path, &s) == 0 ? s.modified : 0; }
/* Calls `each` with every name in a folder, until it gives 0. */
UNUSED static int os_list(const char* path, int (*each)(void*, const char*), void* data) {
    for (size_t room = 256;; room *= 4) {
        syscall_dirent_t* list = (syscall_dirent_t*)malloc(room * sizeof *list);
        if (!list) return 0;
        long n = mos_listdir(path, list, room);
        if (n >= (long)room && room < 65536) { free(list); continue; }
        int ok = n >= 0;
        for (long i = 0; ok && i < n; i++) if (strcmp(list[i].name, ".") && strcmp(list[i].name, "..")) ok = each(data, list[i].name);
        free(list);
        return ok;
    }
}
#endif

/* A whole file, with a 0 byte after it. Free it with free(). */
UNUSED static uint8_t* os_load(const char* path, uint64_t largest, size_t* size, const char** error) {
    os_file f;
    if (!path || !os_open(&f, path)) FAIL(NO_FILE);
    uint64_t n = os_size(&f);
    uint8_t* data = n <= largest ? (uint8_t*)malloc((size_t)n + 1u) : NULL;
    int ok = data && (!n || os_read(&f, 0, data, (size_t)n));
    os_close(&f);
    if (!ok) {
        free(data);
        FAIL(n > largest ? "The file is too large." : data ? "The file could not be read." : NO_MEMORY);
    }
    data[n] = 0;
    *size = (size_t)n;
    return data;
}

/* Writes a file under another name first, so that a full disk never costs
 * the old one. */
UNUSED static int os_save(const char* path, const void* data, size_t size, const char** error) {
    char part[512];
    size_t n = path ? strlen(path) : 0;
    os_file f;
    if (!n || n + 6 > sizeof part || os_is_folder(path)) FAIL(NOT_WRITTEN);
    memcpy(part, path, n);
    memcpy(part + n, ".part", 6);
    if (!os_create(&f, part)) FAIL(NOT_WRITTEN);
    int ok = os_write(&f, data, size);
    ok &= os_close(&f);
    if (!ok || !os_rename(part, path)) { os_delete(part); FAIL(NOT_WRITTEN); }
    return 1;
}

#endif
