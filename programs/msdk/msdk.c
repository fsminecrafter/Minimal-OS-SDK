/*
 * msdk - builds .run apps on Minimal-OS itself, with the gcc in 0:/gcc.
 *
 *     msdk new myapp            a folder with a small windowed app to start from
 *     msdk myapp                builds the folder: myapp.run
 *     msdk hello.c              builds one file: hello.run
 *     msdk --run hello.cpp      builds it and starts it
 *     msdk new --slib mylib     a shared library to start from
 *     msdk --install mylib      builds it and puts it where every app finds it
 *
 * It takes what the SDK's build.sh takes on a PC: a folder needs a main.c or
 * main.cpp, its other sources are compiled too (not tests/ and examples/), and
 * its Resources/ folder goes into the app (Resources/icon.bmp is its icon).
 *
 * The app gets the whole C and C++ library. With --small it is built as
 * build.sh does it on a PC: without one, a little smaller, and with the SDK's
 * own <stdio.h>, <stdlib.h> and <string.h>.
 *
 * This is a Unix program (build it with gcc, not with build.sh), so it can be
 * tried on a PC as well: MSDK_DIR=<the SDK> MSDK_PREFIX=x86_64-...- msdk ...
 */
#include <dirent.h>
#include <errno.h>
#include <spawn.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

#define MAX_SOURCES 1024
#define MAX_FLAGS   128

static const char *sdk;             /* where the SDK is */
static char tool_gcc[256], tool_gxx[256], tool_ld[256];
static char *sources[MAX_SOURCES];
static int source_count;
static const char *flags[MAX_FLAGS], *link_flags[MAX_FLAGS];
static int flag_count, link_count;
static int small, verbose, library;
static const char *library_name;
static int export_count;

static _Noreturn void die(const char *format, ...)
{
    va_list list;
    va_start(list, format);
    fputs("msdk: ", stderr);
    vfprintf(stderr, format, list);
    fputc('\n', stderr);
    va_end(list);
    exit(1);
}

static char *text(const char *format, ...)
{
    char *s;
    va_list list;
    va_start(list, format);
    if (vasprintf(&s, format, list) < 0) die("out of memory");
    va_end(list);
    return s;
}

static int is_dir(const char *path)  { struct stat s; return !stat(path, &s) && S_ISDIR(s.st_mode); }
static int is_file(const char *path) { struct stat s; return !stat(path, &s) && S_ISREG(s.st_mode); }

static int ends_with(const char *s, const char *end)
{
    size_t n = strlen(s), m = strlen(end);
    return n >= m && !strcmp(s + n - m, end);
}
static int is_cxx(const char *s) { return ends_with(s, ".cpp") || ends_with(s, ".cc") || ends_with(s, ".cxx"); }
static int is_source(const char *s) { return ends_with(s, ".c") || is_cxx(s); }

static int by_name(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

/* The names in a folder, sorted, with a NULL at the end. */
static char **names_in(const char *folder)
{
    DIR *d = opendir(folder);
    if (!d) die("cannot read %s: %s", folder, strerror(errno));
    char **list = NULL;
    size_t n = 0;
    for (struct dirent *e; (e = readdir(d)); n++) {
        if (e->d_name[0] == '.') { n--; continue; }
        if (!(list = realloc(list, (n + 2) * sizeof *list))) die("out of memory");
        list[n] = text("%s", e->d_name);
    }
    closedir(d);
    if (!list && !(list = malloc(sizeof *list))) die("out of memory");
    qsort(list, n, sizeof *list, by_name);
    list[n] = NULL;
    return list;
}

static void make_folder(const char *path)
{
    char *p = text("%s", path);
    for (char *q = p + 1; ; q++) {
        if (*q && *q != '/') continue;
        char was = *q;
        *q = 0;
        if (mkdir(p, 0777) && errno != EEXIST && !is_dir(p)) die("cannot create %s: %s", p, strerror(errno));
        if (!(*q = was)) break;
    }
    free(p);
}

static void find_sources(const char *folder)
{
    char **names = names_in(folder);
    for (int i = 0; names[i]; i++) {
        char *path = text("%s/%s", folder, names[i]);
        if (is_dir(path)) {
            if (strcmp(names[i], "tests") && strcmp(names[i], "examples") && strcmp(names[i], "Resources")) find_sources(path);
        } else if (is_source(names[i])) {
            if (source_count == MAX_SOURCES) die("more than %d source files", MAX_SOURCES);
            sources[source_count++] = path;
        }
    }
}

/* ------------------------------------------------------- running programs */

static pid_t start(const char *const *argv)
{
    pid_t pid;
    if (verbose) {
        for (int i = 0; argv[i]; i++) printf(i ? " %s" : "%s", argv[i]);
        putchar('\n');
    }
    fflush(stdout);
    int e = posix_spawnp(&pid, argv[0], NULL, NULL, (char *const *)argv, environ);
    if (e) die("cannot start %s: %s%s", argv[0], strerror(e), e == ENOENT ? " (is the compiler installed? It belongs in 0:/gcc)" : "");
    return pid;
}

static int ended_well(int status) { return WIFEXITED(status) && !WEXITSTATUS(status); }

static void run(const char *const *argv)
{
    int status;
    pid_t pid = start(argv);
    if (waitpid(pid, &status, 0) != pid || !ended_well(status)) {
        if (export_count) die("not built. Is there a function for every MOS_SLIB_IMPORT line in the header?");
        die("%s failed", argv[0]);
    }
}

/* ---------------------------------------------------------------- compile */

static const char *const small_flags[] = {
    "-Os", "-ffunction-sections", "-fdata-sections", "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
    "-fno-asynchronous-unwind-tables", "-fno-unwind-tables", "-fPIE",
};
static const char *const small_cxx[] = { "-std=gnu++11", "-fno-exceptions", "-fno-rtti", "-fno-threadsafe-statics" };

static const char **compile_command(const char *root, const char *source, const char *object)
{
    const char **a = calloc(MAX_FLAGS + 64, sizeof *a);
    int n = 0, cxx = is_cxx(source);
    if (!a) die("out of memory");
    a[n++] = cxx ? tool_gxx : tool_gcc;
    if (small) {
        for (size_t i = 0; i < sizeof small_flags / sizeof *small_flags; i++) a[n++] = small_flags[i];
        if (!cxx) a[n++] = "-std=gnu11";
        else for (size_t i = 0; i < sizeof small_cxx / sizeof *small_cxx; i++) a[n++] = small_cxx[i];
    } else {
        a[n++] = "-O2"; a[n++] = "-ffunction-sections"; a[n++] = "-fdata-sections";
    }
    a[n++] = "-DMINIMALOS_TARGET";
    if (library) {
        a[n++] = "-fPIC";                       /* after -fPIE: the last one counts */
        a[n++] = text("-DMOS_SLIB_SELF=%s", library_name);
    }
    if (root) {
        a[n++] = text("-I%s/src", root);
        a[n++] = text("-I%s/include", root);
    }
    a[n++] = small ? "-I" : "-isystem";
    a[n++] = text("%s/include", sdk);
    for (int i = 0; i < flag_count; i++) a[n++] = flags[i];
    a[n++] = "-c"; a[n++] = source;
    a[n++] = "-o"; a[n++] = object;
    return a;
}

/* ----------------------------------------------------------------- bundle */

/* "MINIRUN1" (a library: "MINISLIB1"), version, count; then for each file its
 * name (64 bytes), offset and size; then the files. As tools/runbundle.py and
 * tools/slibbundle.py make it. */
struct file { char name[64]; char *path; uint32_t offset, size; };
static struct file files[1024];
static int file_count;

static void bundle_add(const char *name, char *path)
{
    struct stat s;
    if (strlen(name) >= 64) die("the name is too long for an app's file: %s", name);
    if (file_count == 1024) die("too many files in Resources");
    if (stat(path, &s)) die("cannot read %s: %s", path, strerror(errno));
    struct file *f = &files[file_count++];
    strcpy(f->name, name);
    f->path = path;
    f->size = (uint32_t)s.st_size;
}

static void bundle_folder(const char *folder, const char *name)
{
    char **names = names_in(folder);
    for (int i = 0; names[i]; i++) {
        char *path = text("%s/%s", folder, names[i]), *inner = text("%s/%s", name, names[i]);
        if (is_dir(path)) bundle_folder(path, inner);
        else bundle_add(inner, path);
    }
}

static void bundle_write(const char *output)
{
    static char buffer[65536];
    char *part = text("%s.part", output);
    const char *magic = library ? "MINISLIB1" : "MINIRUN1";
    uint32_t head[2] = { 1, (uint32_t)file_count }, offset = (uint32_t)strlen(magic) + 8 + 72 * (uint32_t)file_count;
    FILE *out = fopen(part, "wb");
    if (!out) die("cannot write %s: %s", part, strerror(errno));
    fwrite(magic, 1, strlen(magic), out);
    fwrite(head, 4, 2, out);
    for (int i = 0; i < file_count; i++) {
        files[i].offset = offset;
        offset += files[i].size;
        fwrite(files[i].name, 1, 64, out);
        fwrite(&files[i].offset, 4, 1, out);
        fwrite(&files[i].size, 4, 1, out);
    }
    for (int i = 0; i < file_count; i++) {
        FILE *in = fopen(files[i].path, "rb");
        size_t n, total = 0;
        if (!in) die("cannot read %s: %s", files[i].path, strerror(errno));
        while ((n = fread(buffer, 1, sizeof buffer, in))) { fwrite(buffer, 1, n, out); total += n; }
        fclose(in);
        if (total != files[i].size) die("%s changed while it was read", files[i].path);
    }
    int bad = ferror(out);
    if (fclose(out) || bad) { unlink(part); die("cannot write %s: is the disk full?", output); }
    if (rename(part, output)) die("cannot write %s: %s", output, strerror(errno));
}

/* -------------------------------------------------------------- libraries */

static char *headers[256], *exports[4096];
static int header_count;

static void find_headers(const char *folder)
{
    char **names = names_in(folder);
    for (int i = 0; names[i]; i++) {
        char *path = text("%s/%s", folder, names[i]);
        if (is_dir(path)) { if (strcmp(names[i], "tests") && strcmp(names[i], "examples")) find_headers(path); }
        else if (ends_with(names[i], ".h") || ends_with(names[i], ".hpp")) {
            if (header_count == 256) die("too many headers");
            headers[header_count++] = path;
        }
    }
}

/* What the library offers: MOS_SLIB_IMPORT(mylib, function); lines. */
static void find_exports(const char *header)
{
    char line[1024], lib[128], function[256];
    FILE *f = fopen(header, "r");
    if (!f) die("cannot read %s: %s", header, strerror(errno));
    while (fgets(line, sizeof line, f)) {
        if (sscanf(line, " MOS_SLIB_IMPORT( %127[^ ,\t] , %255[A-Za-z0-9_]", lib, function) != 2 || strcmp(lib, library_name)) continue;
        if (export_count == 4096) die("too many functions");
        exports[export_count++] = text("%s", function);
    }
    fclose(f);
}

static char *write_list(char *path, const char *before, const char *each, const char *after)
{
    FILE *f = fopen(path, "w");
    if (!f) die("cannot write %s: %s", path, strerror(errno));
    fputs(before, f);
    for (int i = 0; i < export_count; i++) fprintf(f, each, exports[i]);
    fputs(after, f);
    if (fclose(f)) die("cannot write %s", path);
    return path;
}

static void copy_file(const char *from, const char *to)
{
    static char buffer[65536];
    FILE *in = fopen(from, "rb"), *out = fopen(to, "wb");
    size_t n;
    if (!in) die("cannot read %s: %s", from, strerror(errno));
    if (!out) die("cannot write %s: %s", to, strerror(errno));
    while ((n = fread(buffer, 1, sizeof buffer, in))) fwrite(buffer, 1, n, out);
    int bad = ferror(out) | ferror(in);
    fclose(in);
    if (fclose(out) || bad) die("cannot write %s", to);
}

/* -------------------------------------------------------------------- new */

static const char template[] =
"/* Build and start it:  msdk --run %s\n"
" * The guide to windows, buttons and drawing: 0:/sdk/docs/easyui.md */\n"
"#include <stdio.h>\n"
"#include \"easyui.h\"\n"
"\n"
"static int label, clicks;\n"
"\n"
"static void on_click(int value)\n"
"{\n"
"    (void)value;\n"
"    char text[64];\n"
"    snprintf(text, sizeof text, \"Clicked %%d times\", ++clicks);\n"
"    easyui.settext(label, text);\n"
"}\n"
"\n"
"int main(void)\n"
"{\n"
"    if (!easyui.init(\"%s\", 360, 200)) return 1;\n"
"    label = easyui.createlabel(24, 24, 312, 24, \"Hello from Minimal-OS\");\n"
"    int button = easyui.createbutton(24, 72, 140, 36, \"Click me\");\n"
"    easyui.recallfunc(button, ONCLICK, on_click);\n"
"    return easyui.run();\n"
"}\n";

static const char library_header[] =
"/* %1$s.slib. An app that includes this can call the functions below; the\n"
" * library loads by itself.  Build and install it:  msdk --install %1$s */\n"
"#ifndef %1$s_H\n"
"#define %1$s_H\n"
"#include \"slib.h\"\n"
"#ifdef __cplusplus\n"
"extern \"C\" {\n"
"#endif\n"
"\n"
"int %1$s_add(int a, int b);\n"
"\n"
"/* One line for each function that apps can call. */\n"
"MOS_SLIB_IMPORT(%1$s, %1$s_add);\n"
"\n"
"#ifdef __cplusplus\n"
"}\n"
"#endif\n"
"#endif\n";
static const char library_source[] =
"/* The guide to libraries: 0:/sdk/docs/libraries.md */\n"
"#include \"%1$s.h\"\n"
"\n"
"int %1$s_add(int a, int b)\n"
"{\n"
"    return a + b;\n"
"}\n";

static void new_file(const char *path, const char *format, const char *name)
{
    if (is_file(path)) die("%s is there already", path);
    FILE *f = fopen(path, "w");
    if (!f) die("cannot write %s: %s", path, strerror(errno));
    fprintf(f, format, name);
    if (fclose(f)) die("cannot write %s", path);
}

static int name_fits(const char *name)          /* it becomes part of names in C */
{
    if (!*name || (*name >= '0' && *name <= '9') || strlen(name) > 58) return 0;
    for (; *name; name++) if (!strchr("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_", *name)) return 0;
    return 1;
}

static void new_library(const char *folder)
{
    const char *name = strrchr(folder, '/') ? strrchr(folder, '/') + 1 : folder;
    if (!name_fits(name)) die("a library's name is made of letters, digits and _");
    make_folder(folder);
    char *c = text("%s/%s.c", folder, name), *h = text("%s/%s.h", folder, name);
    new_file(h, library_header, name);
    new_file(c, library_source, name);
    printf("Created %s and %s\nBuild and install it:  msdk --install %s\nThen, in any app:      #include <slib/%s.h>\n", h, c, folder, name);
}

static void new_app(const char *folder)
{
    const char *name = strrchr(folder, '/') ? strrchr(folder, '/') + 1 : folder;
    char *main_c = text("%s/main.c", folder);
    if (!*name) die("give the new app a name");
    if (is_file(main_c)) die("%s is there already", main_c);
    make_folder(folder);
    FILE *f = fopen(main_c, "w");
    if (!f) die("cannot write %s: %s", main_c, strerror(errno));
    fprintf(f, template, folder, name);
    if (fclose(f)) die("cannot write %s", main_c);
    printf("Created %s\nBuild and start it:  msdk --run %s\n", main_c, folder);
}

/* ------------------------------------------------------------------- main */

static void usage(FILE *to)
{
    fputs("Usage: msdk [options] <source.c | source.cpp | folder>\n"
          "       msdk new <name>        a new app to start from\n"
          "       msdk new --slib <name> a new shared library to start from\n"
          "  -o, --output <file.run>    where the app goes (default: here, <name>.run)\n"
          "  --icon <icon.bmp | .ico>   its icon (or put it in the folder as Resources/icon.bmp)\n"
          "  --run                      start it when it is built\n"
          "  --slib                     build a shared library, <name>.slib\n"
          "  --install                  the same, and put it in place for every app:\n"
          "                             0:/programs/libraries and #include <slib/name.h>\n"
          "  --small                    without the C library, as build.sh on a PC does\n"
          "  -v                         show the commands\n"
          "  -D... -I... -O... -W... -f... -std=... -g -l... -L...   for the compiler\n", to);
}

static const char *need(int c, char **v, int *i)
{
    if (*i + 1 >= c) die("%s needs a value", v[*i]);
    return v[++*i];
}

int main(int c, char **v)
{
    const char *input = NULL, *output = NULL, *icon = NULL, *prefix = getenv("MSDK_PREFIX");
    int start_it = 0, install = 0;
    if (!(sdk = getenv("MSDK_DIR"))) sdk = "/sdk";
    if (!prefix) prefix = "";
    snprintf(tool_gcc, sizeof tool_gcc, "%sgcc", prefix);
    snprintf(tool_gxx, sizeof tool_gxx, "%sg++", prefix);
    snprintf(tool_ld, sizeof tool_ld, "%sld", prefix);

    if (c == 3 && !strcmp(v[1], "new") && v[2][0] != '-') { new_app(v[2]); return 0; }
    if (c == 4 && !strcmp(v[1], "new") && !strcmp(v[2], "--slib")) { new_library(v[3]); return 0; }
    for (int i = 1; i < c; i++) {
        const char *a = v[i];
        if (!strcmp(a, "-o") || !strcmp(a, "--output")) output = need(c, v, &i);
        else if (!strcmp(a, "--icon")) icon = need(c, v, &i);
        else if (!strcmp(a, "--run")) start_it = 1;
        else if (!strcmp(a, "--small")) small = 1;
        else if (!strcmp(a, "-v")) verbose = 1;
        else if (!strcmp(a, "-h") || !strcmp(a, "--help")) { usage(stdout); return 0; }
        else if (!strcmp(a, "--slib")) library = 1;
        else if (!strcmp(a, "--install")) library = install = 1;
        else if (a[0] == '-' && a[1] && strchr("lL", a[1])) { if (link_count < 60) link_flags[link_count++] = a; }
        else if (a[0] == '-' && a[1] && strchr("DUIOWfsgm", a[1])) { if (flag_count < 60) flags[flag_count++] = a; }
        else if (a[0] == '-') { usage(stderr); return 2; }
        else if (input) die("one source file or folder at a time (put several files in a folder)");
        else input = a;
    }
    if (!input) { usage(stderr); return 2; }
    if (!is_file(text("%s/include/minimalos.h", sdk)))
        die("the SDK is not in %s. An ISO built with the SDK option has it (0:/sdk).", sdk);

    /* What to build, and what it is called. */
    const char *root = NULL;
    char *name, *full;
    if (!(full = realpath(input, NULL))) die("no such file or folder: %s", input);
    if (is_dir(full)) {
        root = full;
        if (!library && !is_file(text("%s/main.c", root)) && !is_file(text("%s/main.cpp", root))) die("no main.c or main.cpp in %s", input);
        find_sources(root);
        if (!source_count) die("no C or C++ files in %s", input);
        name = text("%s", strrchr(full, '/') + 1);
    } else {
        if (!is_source(full)) die("not a C or C++ file: %s", input);
        sources[source_count++] = full;
        name = text("%s", strrchr(full, '/') + 1);
        *strrchr(name, '.') = 0;
    }
    if (library) {
        if (start_it) die("a library can't be started. Build an app that uses it.");
        if (strlen(name) > 58) die("the library's name is too long");
        small = 1;
        library_name = name;
        char *folder = root ? text("%s", root) : text("%s", full);
        if (!root) *strrchr(folder, '/') = 0;
        if (root) find_headers(is_dir(text("%s/include", root)) ? text("%s/include", root) : root);
        else if (is_file(text("%s/%s.h", folder, name))) headers[header_count++] = text("%s/%s.h", folder, name);
        for (int i = 0; i < header_count; i++) find_exports(headers[i]);
        if (!output && install) { make_folder("/programs/libraries"); output = text("/programs/libraries/%s.slib", name); }
    }
    if (!output) output = text("%s.%s", name, library ? "slib" : "run");
    if (is_dir(output)) output = text("%s/%s.%s", output, name, library ? "slib" : "run");
    if (icon && !is_file(icon)) die("no such icon: %s", icon);

    char *work = text("/tmp/msdk/%s", name), *elf = text("%s/main.elf", work);
    make_folder(work);
    if (small) sources[source_count++] = text("%s/%s", sdk, library ? "slibcrt.c" : "crt0.c");

    /* Compile, as many at a time as there are processors. */
    long at_once = sysconf(_SC_NPROCESSORS_ONLN);
    if (at_once < 1) at_once = 1;
    if (at_once > 16) at_once = 16;
    const char **objects = calloc((size_t)source_count + 1, sizeof *objects);
    int next = 0, running = 0, failed = 0, any_cxx = 0;
    if (!objects) die("out of memory");
    while (running || (next < source_count && !failed)) {
        if (next < source_count && !failed && running < at_once) {
            any_cxx |= is_cxx(sources[next]);
            objects[next] = text("%s/%d.o", work, next);
            unlink(objects[next]);
            if (source_count > 1 && !verbose) {
                const char *shown = sources[next];
                if (root && !strncmp(shown, root, strlen(root))) shown += strlen(root) + 1;
                printf("  %s\n", shown);
            }
            start(compile_command(root, sources[next], objects[next]));
            next++;
            running++;
            continue;
        }
        int status;
        if (wait(&status) < 0) break;
        running--;
        if (!ended_well(status)) failed = 1;
    }
    if (failed) { fputs("msdk: not built\n", stderr); return 1; }

    /* Link. */
    const char **link = calloc((size_t)source_count + 96, sizeof *link);
    int n = 0;
    if (!link) die("out of memory");
    if (library) {
        link[n++] = tool_ld;
        link[n++] = "-shared"; link[n++] = "-Bsymbolic"; link[n++] = "-S"; link[n++] = "-z"; link[n++] = "defs";
        link[n++] = "--hash-style=sysv"; link[n++] = "--gc-sections";
        link[n++] = "-T"; link[n++] = text("%s/slib.ld", sdk);
        if (export_count) {
            link[n++] = "--no-undefined-version";       /* each of them must be there */
            link[n++] = text("--version-script=%s", write_list(text("%s/exports.map", work), "{ global:\n", "%s;\n", "local: *; };\n"));
        }
    } else if (small) {
        link[n++] = tool_ld; link[n++] = "--no-warn-rwx-segments";
        link[n++] = "-pie"; link[n++] = "--gc-sections"; link[n++] = "--no-dynamic-linker";
        link[n++] = "-T"; link[n++] = text("%s/link.ld", sdk);
        link[n++] = "-e"; link[n++] = "_start";
    } else {
        link[n++] = any_cxx ? tool_gxx : tool_gcc;
        link[n++] = "-Wl,--gc-sections"; link[n++] = "-s";
    }
    for (int i = 0; i < source_count; i++) link[n++] = objects[i];
    for (int i = 0; i < link_count; i++) link[n++] = link_flags[i];
    link[n++] = "-o"; link[n++] = elf;
    run(link);

    /* Pack. */
    bundle_add(library ? "library.elf" : "main.elf", elf);
    if (library) {
        if (export_count) bundle_add("exports.txt", write_list(text("%s/exports.txt", work), "", "%s\n", ""));
        for (int i = 0; i < header_count; i++) {
            const char *inner = strrchr(headers[i], '/') + 1;
            if (root) {
                char *top = is_dir(text("%s/include", root)) ? text("%s/include/", root) : text("%s/", root);
                inner = headers[i] + strlen(top);
            }
            bundle_add(text("include/%s", inner), headers[i]);
        }
    }
    if (icon) bundle_add(ends_with(icon, ".ico") ? "icon.ico" : "icon.bmp", text("%s", icon));
    if (root && is_dir(text("%s/Resources", root))) bundle_folder(text("%s/Resources", root), "Resources");
    bundle_write(output);
    for (int i = 0; i < source_count; i++) unlink(objects[i]);
    unlink(elf);
    if (library) { unlink(text("%s/exports.map", work)); unlink(text("%s/exports.txt", work)); }
    rmdir(work);
    struct stat s;
    printf("Built %s (%ld KB)\n", output, stat(output, &s) ? 0L : (long)((s.st_size + 1023) / 1024));

    if (install) {
        char *to = text("%s/include/slib", sdk);
        make_folder(to);
        for (int i = 0; i < header_count; i++) copy_file(headers[i], text("%s%s", to, strrchr(headers[i], '/')));
        if (header_count) printf("Use it in any app with  #include <slib/%s>\n", strrchr(headers[0], '/') + 1);
    }
    if (start_it) {
        char *path = strchr(output, '/') ? text("%s", output) : text("./%s", output);
        const char *argv[] = { path, NULL };
        int status;
        pid_t pid = start(argv);
        waitpid(pid, &status, 0);
        return WIFEXITED(status) ? WEXITSTATUS(status) : 1;
    }
    return 0;
}
