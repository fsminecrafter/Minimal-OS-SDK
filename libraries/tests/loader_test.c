/* The loader in include/slib.h, on Linux: memory from mmap, files from the
 * folder it runs in, and libraries that build.sh made. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <pthread.h>
#include "check.h"
#define MINIMALOS_SDK_H
#define MINIMALOS_VM_H
#define SYS_O_RDONLY 0
#define MOS_VM_PROT_READ PROT_READ
#define MOS_VM_PROT_RW (PROT_READ | PROT_WRITE)
#define MOS_VM_PROT_RX (PROT_READ | PROT_EXEC)
#define mos_exit exit
static long mos_seek(long fd, long at) { return lseek((int)fd, at, SEEK_SET); }
static long mos_read(long fd, void* d, size_t n) { return read((int)fd, d, n); }
static long mos_close(long fd) { return close((int)fd); }
static long mos_size(long fd) { struct stat s; return fstat((int)fd, &s) ? -1 : s.st_size; }
static long mos_exists(const char* p) { return !access(p, F_OK); }
static long mos_is_dir(const char* p) { struct stat s; return !stat(p, &s) && S_ISDIR(s.st_mode); }
static long mos_open(const char* p, long f) { (void)f; return open(p, O_RDONLY); }
static long mos_sleep(long ms) { return usleep((useconds_t)ms * 1000); }
static long mos_write(const char* s, size_t n) { return write(1, s, n); }
static int maps;
static void* mos_vm_map_ex(void* h, size_t n, unsigned p, unsigned f, long* why) { (void)h; (void)f; (void)why; void* a = mmap(NULL, n, (int)p, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); maps += a != MAP_FAILED; return a == MAP_FAILED ? NULL : a; }
static long mos_vm_unmap(void* a, size_t n) { maps--; return munmap(a, n); }
static long mos_vm_protect(void* a, size_t n, unsigned p) { return mprotect(a, n, (int)p); }
#include "slib.h"

double lib_mix(int a, double b, int c, double d, int e, int f, int g, int h, double i);
int lib_started(void);
const char* lib_word(int i);
int lib_call(int i, int x);
int lib_count(void);
MOS_SLIB_IMPORT(testlib, lib_mix);
MOS_SLIB_IMPORT(testlib, lib_started);
MOS_SLIB_IMPORT(testlib, lib_word);
MOS_SLIB_IMPORT(testlib, lib_call);
MOS_SLIB_IMPORT(testlib, lib_count);
int not_in_it(void);
MOS_SLIB_IMPORT(testlib, not_in_it);
int from_missing(void);
MOS_SLIB_IMPORT(missing, from_missing);
int thread_count(void);
MOS_SLIB_IMPORT(threadlib, thread_count);

static void* many(void* p) { *(int*)p = thread_count(); return NULL; }
static int child(int (*f)(void), char* said) {
    int p[2], status;
    if (pipe(p)) return -1;
    fflush(stdout);
    pid_t pid = fork();
    if (!pid) { dup2(p[1], 1); f(); _exit(0); }
    close(p[1]);
    ssize_t n = read(p[0], said, 199);
    said[n < 0 ? 0 : n] = 0;
    close(p[0]);
    waitpid(pid, &status, 0);
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}
static int prot_of(const void* a) {
    char line[300], x[5]; unsigned long from, to; int r = -1;
    FILE* f = fopen("/proc/self/maps", "r");
    while (fgets(line, sizeof line, f)) if (sscanf(line, "%lx-%lx %4s", &from, &to, x) == 3 && (unsigned long)a >= from && (unsigned long)a < to) r = (x[0] == 'r') | (x[1] == 'w') << 1 | (x[2] == 'x') << 2;
    fclose(f);
    return r;
}

int main(int c, char** v) {
    char said[200];
    CHECK(system("mkdir -p testlib && cat > testlib/lib.c <<'E'\n"
        "static int started; static const char* const words[] = {\"one\", \"two\"};\n"
        "__attribute__((constructor)) static void go(void) { started += 7; }\n"
        "static int twice(int x) { return x * 2; } static int less(int x) { return x - 1; }\n"
        "int (*table[])(int) = {twice, less}; int counter;\n"
        "extern int maybe(void) __attribute__((weak));\n"
        "double lib_mix(int a, double b, int c, double d, int e, int f, int g, int h, double i) { return a + b * 10 + c * 100 + d * 1000 + e * 1e4 + f * 1e5 + g * 1e6 + h * 1e7 + i * 1e8; }\n"
        "int lib_started(void) { return started + (maybe ? maybe() : 0); }\nconst char* lib_word(int i) { return words[i]; }\nint lib_call(int i, int x) { return table[i](x); }\nint lib_count(void) { return ++counter; }\nint hidden(void) { return 1; }\n"
        "E\n"
        "printf 'MOS_SLIB_IMPORT(testlib, lib_mix);\\n  MOS_SLIB_IMPORT( testlib , lib_started );\\nMOS_SLIB_IMPORT(testlib, lib_word);\\nMOS_SLIB_IMPORT(testlib, lib_call);\\nMOS_SLIB_IMPORT(testlib, lib_count);\\n' > testlib/lib.h\n"
        "mkdir -p threadlib && printf 'static int n;\\n__attribute__((constructor)) static void go(void) { n++; for (volatile int i = 0; i < 30000000; i++) {} }\\nint thread_count(void) { return n; }\\n' > threadlib/a.c\n"
        "\"$SDK/build.sh\" --slib --output testlib.slib testlib > /dev/null && \"$SDK/build.sh\" --slib --output threadlib.slib threadlib > /dev/null\n") == 0);
    CHECK(lib_mix(1, 2, 3, 4, 5, 6, 7, 8, 9) == 1 + 20 + 300 + 4000 + 5e4 + 6e5 + 7e6 + 8e7 + 9e8);
    CHECK(lib_mix(1, 2, 3, 4, 5, 6, 7, 8, 9) == 987654321);
    CHECK(lib_started() == 7 && !strcmp(lib_word(1), "two") && lib_call(0, 21) == 42 && lib_call(1, 21) == 20 && lib_count() == 1 && lib_count() == 2);
    mos_slib_t* lib = mos_slib_open("testlib");
    CHECK(lib && lib == mos_slib_open("./testlib.slib") && MOS_SLIB_READY(testlib) && mos_slib_count == 1);
    CHECK(prot_of(mos_slib_symbol(lib, "lib_mix")) == 5 && prot_of(lib_word(0)) == 1);
    CHECK(!mos_slib_symbol(lib, "hidden") && !strcmp(mos_slib_error(), "testlib.slib has no hidden") && !mos_slib_symbol(lib, "counter"));
    CHECK(child(from_missing, said) == 127 && !strcmp(said, "the library missing.slib is not on this drive\n"));
    CHECK(child(not_in_it, said) == 127 && !strcmp(said, "testlib.slib has no not_in_it\n"));
    CHECK(!MOS_SLIB_READY(missing) && !mos_slib_open("") && !mos_slib_open("a/") && !mos_slib_open(".") && mos_slib_count == 1);
    /* Eight threads at once: loaded once, and nobody gets it half done. */
    pthread_t t[8]; int got[8], sum = 0;
    for (int i = 0; i < 8; i++) pthread_create(&t[i], NULL, many, &got[i]);
    for (int i = 0; i < 8; i++) { pthread_join(t[i], NULL); sum += got[i]; }
    CHECK(sum == 8 && mos_slib_count == 2);
    CHECK(system("printf 'not one at all, just text' > text.slib; mkdir -p dir.slib; head -c 5000 testlib.slib > cut.slib; printf MINISLIB1 > tiny.slib") == 0);
    CHECK(!mos_slib_open("text") && !strcmp(mos_slib_error(), "text.slib can't be used: it is not a library") && !mos_slib_open("tiny") && !mos_slib_open("dir") && !mos_slib_open("cut") && !strcmp(mos_slib_error(), "cut.slib can't be used: it is damaged"));
    CHECK(maps == 2);
    if (c > 1) {
        /* Damaged ones: refused or loaded, never a read or write outside. Its
         * start-up functions are not run: damaged code may do anything. */
        FILE* f = fopen("testlib.slib", "rb"); static unsigned char d[100000]; size_t n = fread(d, 1, sizeof d, f), m; fclose(f);
        unsigned elf; memcpy(&elf, d + 17 + 64, 4);
        time_t end = time(NULL) + 8; unsigned long rounds = 0, loaded = 0;
        int fd = memfd_create("lib", 0);
        for (rnd_state = (unsigned)end; time(NULL) < end; rounds++) {
            unsigned char* x = damage(d + elf, n - elf, &m);
            mos_slib_t l = {0};
            unsigned long long dyn; memcpy(&dyn, d + elf + 0x40 + 3 * 56 + 8, 8);
            if (m == n - elf && rnd(3)) { memcpy(x, d + elf, rnd(2) ? 0x200 : 0); unsigned long long val = rnd(2) ? rnd(1 << 14) : (unsigned long long)rnd(1 << 24) << rnd(40); memcpy(x + dyn + 16 * rnd(14) + 8 * rnd(2), &val, 8); }
            for (unsigned long long q = dyn; q + 16 <= m && q < dyn + 300; q += 16) if (x[q] == 27 || x[q] == 25) memset(x + q + 8, 0, 8);
            if (ftruncate(fd, 0) || pwrite(fd, x, m, 0) != (ssize_t)m) abort();
            if (!mos_slib_map_(&l, fd, 0, m)) { loaded++; mos_slib_symbol(&l, "lib_mix"); mos_vm_unmap(l.base, l.size); }
            free(x);
        }
        printf("loader: %lu damaged libraries, %lu of them still loaded\n", rounds, loaded);
        CHECK(maps == 2);
    }
    (void)v;
    return done("loader");
}
