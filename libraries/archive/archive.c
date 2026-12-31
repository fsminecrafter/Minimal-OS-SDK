/* archive.slib - see include/slib/archive.h. */
#include "slib/archive.h"
#include "../common/deflate.h"
#include "../common/date.h"
#include "../common/alloc.h"

#define LARGEST (1u << 30)                  /* that is unpacked into memory */
#define NAME_MAX_ 1024

static const char DAMAGED[] = "The archive is damaged.";
static const char NOT_KNOWN[] = "This is not an archive that can be opened. ZIP, TAR, TAR.GZ and GZ can.";
static const char LARGE[] = "The file is too large to be unpacked.";
static const char STOPPED[] = "Stopped.";

typedef struct { archive_entry_t e; uint64_t at; uint32_t crc; uint16_t method, flags; } item_t;

struct archive {
    int kind;                               /* 0 zip, 1 tar, 2 gzip */
    os_file file;                           /* zip */
    uint64_t file_size;
    uint8_t* data;                          /* tar, gzip: all of it */
    size_t size;
    item_t* items;
    int count, room;
};

static uint32_t le16(const uint8_t* p) { return p[0] | (uint32_t)p[1] << 8; }
static uint32_t le32(const uint8_t* p) { return le16(p) | le16(p + 2) << 16; }

/* The name as it is used here: no drive, no .., no / at the start or end. */
static char* clean(const char* s, size_t n) {
    char* out = (char*)pool_alloc(n + 2);
    size_t o = 0;
    if (!out) return NULL;
    for (size_t i = 0; i < n;) {
        size_t end = i;
        while (end < n && s[end] != '/' && s[end] != '\\') end++;
        size_t len = end - i;
        if (len && !(len == 1 && s[i] == '.') && !(len == 2 && s[i] == '.' && s[i + 1] == '.')) {
            if (o) out[o++] = '/';
            for (; i < end; i++) out[o++] = s[i] == ':' || (unsigned char)s[i] < 32 || s[i] == 127 ? '_' : s[i];
        }
        i = end + 1;
    }
    if (!o) out[o++] = '_';
    out[o] = 0;
    return out;
}

static item_t* add_item(archive_t* a, const char* name, size_t n) {
    if (a->count == a->room) {
        int room = a->room ? a->room * 2 : 64;
        item_t* more = (item_t*)realloc(a->items, (size_t)room * sizeof *more);
        if (!more) return NULL;
        a->items = more;
        a->room = room;
    }
    item_t* it = &a->items[a->count];
    memset(it, 0, sizeof *it);
    if (!(it->e.name = clean(name, n))) return NULL;
    a->count++;
    return it;
}

/* "./" in an archive is the folder it is unpacked to. */
static void drop_root(archive_t* a, const char* name, size_t n) {
    for (size_t i = 0; i < n; i++) if (name[i] != '.' && name[i] != '/') return;
    if (a->items[a->count - 1].e.folder) pool_free((void*)a->items[--a->count].e.name);
}

/* -------------------------------------------------------------------- zip */

static const char* open_zip(archive_t* a) {
    uint8_t tail[22 + 4096], *end = NULL;
    /* The end record is the last thing, but for a comment of up to 64 KB. */
    for (uint64_t back = 0; !end && back < 65536 + 22;) {
        uint64_t stop = a->file_size - back, start = stop > sizeof tail ? stop - sizeof tail : 0;
        size_t n = (size_t)(stop - start);
        if (n < 22) break;
        if (!os_read(&a->file, start, tail, n)) return DAMAGED;
        for (size_t i = n - 22 + 1; i-- > 0;)
            if (le32(tail + i) == 0x06054B50u && start + i + 22 + le16(tail + i + 20) <= a->file_size) { end = tail + i; break; }
        if (!start) break;
        back += sizeof tail - 21;
    }
    if (!end) return DAMAGED;
    uint32_t count = le16(end + 10), size = le32(end + 12), at = le32(end + 16);
    if (count == 0xFFFF || at == 0xFFFFFFFFu) return "Archives of more than 4 GB or 65534 files can't be opened yet.";
    if (at > a->file_size || size > a->file_size - at) return DAMAGED;
    uint8_t* dir = (uint8_t*)malloc((size_t)size + 1);
    const char* why = DAMAGED;
    if (!dir) return NO_MEMORY;
    if (size && !os_read(&a->file, at, dir, size)) goto out;
    for (size_t p = 0; count--;) {
        if (size - p < 46 || le32(dir + p) != 0x02014B50u) goto out;
        const uint8_t* d = dir + p;
        size_t n = le16(d + 28), whole = 46 + n + le16(d + 30) + le16(d + 32);
        if (whole > size - p) goto out;
        item_t* it = add_item(a, (const char*)d + 46, n);
        if (!it) { why = NO_MEMORY; goto out; }
        it->flags = (uint16_t)le16(d + 8);
        it->method = (uint16_t)le16(d + 10);
        it->crc = le32(d + 16);
        it->e.packed = le32(d + 20);
        it->e.size = le32(d + 24);
        it->at = le32(d + 42);
        it->e.folder = n && (d[45 + n] == '/' || d[45 + n] == '\\');
        uint32_t t = le16(d + 12), day = le16(d + 14), m = day >> 5 & 15;
        if (m >= 1 && m <= 12 && (day & 31)) it->e.modified = days_from(1980 + (day >> 9), m, day & 31) * 86400 + (t >> 11) * 3600 + (t >> 5 & 63) * 60 + (t & 31) * 2;
        drop_root(a, (const char*)d + 46, n);
        p += whole;
    }
    why = NULL;
out:
    free(dir);
    return why;
}

/* -------------------------------------------------------------------- tar */

static uint64_t octal(const uint8_t* p, int n) {
    uint64_t v = 0;
    if (p[0] & 0x80) {                      /* GNU's way for large numbers */
        for (int i = 1; i < n; i++) v = v << 8 | p[i];
        return v;
    }
    for (int i = 0; i < n && p[i] && (p[i] != ' ' || !v); i++) if (p[i] >= '0' && p[i] <= '7') v = v << 3 | (uint64_t)(p[i] - '0');
    return v;
}
static int is_tar(const uint8_t* d, size_t n) {
    uint32_t sum = 0;
    if (n < 512 || !d[0]) return 0;
    for (int i = 0; i < 512; i++) sum += i >= 148 && i < 156 ? 32u : d[i];
    return sum == octal(d + 148, 8);
}
static size_t length_of(const uint8_t* s, size_t most) { size_t n = 0; while (n < most && s[n]) n++; return n; }

static const char* open_tar(archive_t* a) {
    const char* longer = NULL;              /* a name too long for the next header */
    size_t longer_size = 0;
    for (size_t p = 0; p + 512 <= a->size;) {
        const uint8_t* h = a->data + p;
        if (!h[0]) return NULL;
        if (!is_tar(h, a->size - p)) return DAMAGED;
        uint64_t size = octal(h + 124, 12);
        const uint8_t* body = h + 512;
        const char type = (char)h[156];
        p += 512;
        if (type == '1' || type == '2' || type == '3' || type == '4' || type == '6') size = 0;
        if (size > a->size - p) return "The archive is cut off.";
        if (type == 'L') { longer = (const char*)body; longer_size = length_of(body, (size_t)size); }
        else if (type == 'x') {             /* "26 path=folder/name\n" lines */
            for (size_t q = 0; q < size;) {
                size_t len = 0, k = q;
                while (k < size && body[k] >= '0' && body[k] <= '9' && len < 100000000) len = len * 10 + (size_t)(body[k++] - '0');
                if (len < 7 || len > size - q || k >= q + len) break;
                if (q + len - k > 7 && !memcmp(body + k, " path=", 6)) { longer = (const char*)body + k + 6; longer_size = q + len - 1 - (k + 6); }
                q += len;
            }
        } else {
            if (type == '0' || type == 0 || type == '7' || type == '5') {
                char name[256 + 2];
                size_t n = 0;
                if (!memcmp(h + 257, "ustar", 5) && h[345]) { n = length_of(h + 345, 155); memcpy(name, h + 345, n); name[n++] = '/'; }
                size_t m = length_of(h, 100);
                memcpy(name + n, h, m);
                n += m;
                item_t* it = longer ? add_item(a, longer, longer_size) : add_item(a, name, n);
                if (!it) return NO_MEMORY;
                it->e.folder = type == '5' || (!longer && n && name[n - 1] == '/');
                it->e.size = it->e.packed = it->e.folder ? 0 : size;
                it->e.modified = (int64_t)octal(h + 136, 12);
                it->at = p;
                if (!longer) drop_root(a, name, n);
            }
            longer = NULL;
        }
        p += ((size_t)size + 511) & ~(size_t)511;
        if (p > a->size) break;
    }
    return NULL;
}

/* ------------------------------------------------------------------- gzip */

/* Unpacks all parts of a gzip file. The name in it goes to *name. */
static uint8_t* gunzip(const uint8_t* d, size_t n, size_t most, size_t* size, const char** name, size_t* name_size, const char** why) {
    df_in s;
    memset(&s, 0, sizeof s);
    s.in = d; s.size = n; s.max = most;
    *why = DAMAGED;
    if (name) *name = NULL;
    do {
        size_t p = s.pos, start = s.len;
        if (n - p < 18 || d[p] != 31 || d[p + 1] != 139 || d[p + 2] != 8) {
            if (p) break;                   /* something else after it: leave it */
            goto bad;
        }
        unsigned flags = d[p + 3];
        p += 10;
        if (flags & 4) { if (n - p < 2 || n - p - 2 < le16(d + p)) goto bad; p += 2 + le16(d + p); }
        for (unsigned bit = 8; bit <= 16; bit <<= 1) {      /* name, comment */
            if (!(flags & bit)) continue;
            size_t len = length_of(d + p, n - p);
            if (len == n - p) goto bad;
            if (bit == 8 && name && !*name) { *name = (const char*)d + p; *name_size = len; }
            p += len + 1;
        }
        if (flags & 2) p += 2;
        if (p > n) goto bad;
        s.pos = p; s.bits = 0; s.have = 0; s.over = 0;
        if (!df_unpack(&s)) { *why = s.bad == 2 ? LARGE : s.bad == 3 ? NO_MEMORY : DAMAGED; goto bad; }
        if (n - s.pos < 8 || le32(d + s.pos) != crc32_add(0, s.out + start, s.len - start) || le32(d + s.pos + 4) != (uint32_t)(s.len - start)) goto bad;
        s.pos += 8;
    } while (s.pos < n);
    if (!s.out && !(s.out = (uint8_t*)malloc(1))) { *why = NO_MEMORY; goto bad; }
    s.out[s.len] = 0;                       /* df_room() leaves space for it */
    *size = s.len;
    return s.out;
bad:
    free(s.out);
    return NULL;
}

void* archive_gunzip(const void* data, size_t size, size_t* out_size, const char** error) {
    const char* why;
    uint8_t* out = gunzip((const uint8_t*)data, size, LARGEST, out_size, NULL, NULL, &why);
    if (!out) FAIL(why);
    return out;
}

void* archive_gzip(const void* data, size_t size, size_t* packed, const char** error) {
    static const uint8_t head[10] = {31, 139, 8, 0, 0, 0, 0, 0, 0, 255};
    df_out o;
    memset(&o, 0, sizeof o);
    df_out_bytes(&o, head, 10);
    df_pack(&o, (const uint8_t*)data, size);
    df_put(&o, crc32_add(0, data, size), 32);
    df_put(&o, (uint32_t)size, 32);
    if (o.bad) { free(o.out); FAIL(NO_MEMORY); }
    *packed = o.len;
    return o.out;
}
void archive_free_data(void* data) { free(data); }

/* ------------------------------------------------------------------- open */

archive_t* archive_open(const char* path, const char** error) {
    uint8_t head[512];
    const char* why = NOT_KNOWN;
    archive_t* a = (archive_t*)calloc(1, sizeof *a);
    if (!a) FAIL(NO_MEMORY);
    if (!path || !os_open(&a->file, path)) { free(a); FAIL(NO_FILE); }
    a->file_size = os_size(&a->file);
    size_t n = a->file_size < sizeof head ? (size_t)a->file_size : sizeof head;
    if (n < 4 || !os_read(&a->file, 0, head, n)) goto bad;
    if (head[0] == 'P' && head[1] == 'K' && (le16(head + 2) == 0x0403 || le16(head + 2) == 0x0605)) {
        if ((why = open_zip(a))) goto bad;
        return a;
    }
    a->kind = head[0] == 31 && head[1] == 139 ? 2 : is_tar(head, n) ? 1 : 0;
    if (!a->kind) goto bad;
    if (!(a->data = os_load(path, LARGEST, &a->size, &why))) goto bad;
    if (a->kind == 2) {
        size_t size, name_size = 0;
        const char* name, *slash = path;
        uint8_t* packed = a->data;
        uint64_t was = a->size;
        a->data = gunzip(packed, a->size, LARGEST, &size, &name, &name_size, &why);
        if (!a->data) { free(packed); goto bad; }
        a->size = size;
        if (is_tar(a->data, size)) a->kind = 1;
        else {
            if (!name || !name_size) {      /* photo.jpg.gz -> photo.jpg */
                for (const char* s = path; *s; s++) if (*s == '/' || *s == ':') slash = s + 1;
                name = slash;
                name_size = strlen(slash);
                if (name_size > 3 && name[name_size - 3] == '.') name_size -= 3;
            }
            item_t* it = add_item(a, name, name_size);
            if (it) { it->e.size = size; it->e.packed = was; }
            else why = NO_MEMORY;
        }
        free(packed);
        if (a->kind == 2 && !a->count) goto bad;
    }
    if (a->kind == 1 && (why = open_tar(a))) goto bad;
    os_close(&a->file);
    return a;
bad:
    os_close(&a->file);
    a->kind = 2;
    archive_close(a);
    FAIL(why);
}

void archive_close(archive_t* a) {
    if (!a) return;
    if (!a->kind) os_close(&a->file);
    for (int i = 0; i < a->count; i++) pool_free((void*)a->items[i].e.name);
    free(a->items);
    free(a->data);
    free(a);
}

const char* archive_kind(const archive_t* a) { static const char kinds[][5] = {"zip", "tar", "gzip"}; return kinds[a->kind]; }
int archive_count(const archive_t* a) { return a ? a->count : 0; }
const archive_entry_t* archive_entry(const archive_t* a, int i) { return a && i >= 0 && i < a->count ? &a->items[i].e : NULL; }
int archive_find(const archive_t* a, const char* name) {
    for (int i = 0; a && i < a->count; i++) if (!strcmp(a->items[i].e.name, name)) return i;
    return -1;
}

void* archive_read(archive_t* a, int i, size_t* size, const char** error) {
    if (!archive_entry(a, i) || a->items[i].e.folder) FAIL("There is no such file in the archive.");
    const item_t* it = &a->items[i];
    if (it->e.size > LARGEST) FAIL(LARGE);
    const size_t n = (size_t)it->e.size, packed = (size_t)it->e.packed;
    uint8_t* out = NULL, *in = NULL, head[30];
    const char* why = DAMAGED;
    if (a->kind) {
        if (!(out = (uint8_t*)malloc(n + 1))) FAIL(NO_MEMORY);
        memcpy(out, a->data + it->at, n);
        goto done;
    }
    if (it->flags & 1) FAIL("The archive has a password. Those can't be unpacked yet.");
    if (it->method != 0 && it->method != 8) FAIL("The file is packed in a way that can't be unpacked yet.");
    if (it->at + 30 > a->file_size || !os_read(&a->file, it->at, head, 30) || le32(head) != 0x04034B50u) FAIL(DAMAGED);
    uint64_t at = it->at + 30 + le16(head + 26) + le16(head + 28);
    if (at > a->file_size || packed > a->file_size - at || (!it->method && packed != n) || (n > 1032 * (uint64_t)packed + 1032)) FAIL(DAMAGED);
    in = (uint8_t*)malloc(packed + 1);
    if (it->method) out = (uint8_t*)malloc(n + 1);
    if (!in || (it->method && !out)) { why = NO_MEMORY; goto bad; }
    if (packed && !os_read(&a->file, at, in, packed)) goto bad;
    if (it->method) {
        df_in s;
        memset(&s, 0, sizeof s);
        s.in = in; s.size = packed;
        s.out = out; s.cap = s.max = n; s.fixed = 1;
        if (!df_unpack(&s) || s.len != n) goto bad;
        free(in);
    } else out = in;
    in = NULL;
    if (crc32_add(0, out, n) != it->crc) goto bad;
done:
    out[n] = 0;
    *size = n;
    return out;
bad:
    free(in);
    free(out);
    FAIL(why);
}

/* Makes the folders that a path goes through. */
static void make_parents(char* path) {
    for (char* s = path; *s; s++)
        if (*s == '/' && s > path && s[-1] != ':') {
            *s = 0;
            if (!os_is_folder(path)) os_make_folder(path);
            *s = '/';
        }
}

int archive_extract(archive_t* a, int i, const char* path, const char** error) {
    char to[NAME_MAX_ + 2];
    size_t n = path ? strlen(path) : 0, size;
    if (!archive_entry(a, i)) FAIL("There is no such file in the archive.");
    if (!n || n > NAME_MAX_) FAIL(NOT_WRITTEN);
    memcpy(to, path, n + 1);
    make_parents(to);
    if (a->items[i].e.folder) {
        if (!os_is_folder(to)) os_make_folder(to);
        if (!os_is_folder(to)) FAIL(NOT_WRITTEN);
        return 1;
    }
    void* data = archive_read(a, i, &size, error);
    if (!data) return 0;
    int ok = os_save(to, data, size, error);
    free(data);
    return ok;
}

int archive_extract_all(archive_t* a, const char* folder, archive_progress_t progress, void* data, const char** error) {
    char path[NAME_MAX_ + 2];
    size_t base = folder ? strlen(folder) : 0;
    if (!a || !base || base > NAME_MAX_ - 2) FAIL(NOT_WRITTEN);
    memcpy(path, folder, base);
    if (path[base - 1] != '/') path[base++] = '/';
    path[base] = 0;
    make_parents(path);
    for (int i = 0; i < a->count; i++) {
        const char* name = a->items[i].e.name;
        size_t n = strlen(name);
        if (progress && !progress(data, i, a->count, name)) FAIL(STOPPED);
        if (base + n > NAME_MAX_) FAIL("A name in the archive is too long.");
        memcpy(path + base, name, n + 1);
        if (!archive_extract(a, i, path, error)) return 0;
    }
    return 1;
}

/* ------------------------------------------------------------------ write */

struct archive_writer {
    os_file file;
    char path[512], part[512];
    df_out dir;                             /* the list at the end */
    uint64_t at;
    uint32_t count;
    const char* why;                        /* NULL while all is well */
    archive_progress_t progress;
    void* progress_data;
};

archive_writer_t* archive_create(const char* path, const char** error) {
    size_t n = path ? strlen(path) : 0;
    if (!n || n + 6 > sizeof((archive_writer_t*)0)->path || os_is_folder(path)) FAIL(NOT_WRITTEN);
    archive_writer_t* w = (archive_writer_t*)calloc(1, sizeof *w);
    if (!w) FAIL(NO_MEMORY);
    memcpy(w->path, path, n + 1);
    memcpy(w->part, path, n);
    memcpy(w->part + n, ".part", 6);
    if (!os_create(&w->file, w->part)) { free(w); FAIL(NOT_WRITTEN); }
    return w;
}

static int add_entry(archive_writer_t* w, const char* name, const uint8_t* data, size_t size, int folder, int64_t modified, const char** error) {
    uint8_t h[46];
    df_out o;
    memset(&o, 0, sizeof o);
    if (w->why) FAIL(w->why);
    if (w->progress && !w->progress(w->progress_data, (int)w->count, 0, name)) FAIL(w->why = STOPPED);
    char* safe = clean(name, strlen(name));
    if (!safe) FAIL(NO_MEMORY);
    size_t n = strlen(safe);
    if (folder) safe[n++] = '/';            /* clean() leaves room */
    int method = 0;
    if (size > 32) {
        df_pack(&o, data, size);
        if (o.bad) { free(o.out); pool_free(safe); FAIL(NO_MEMORY); }
        method = o.len < size ? 8 : 0;
    }
    size_t packed = method ? o.len : size;
    if (w->at + packed + n + 30 > 0xFFFFFFFEu || w->count >= 65534 || n > 65535) {
        free(o.out); pool_free(safe);
        FAIL("The archive would be too large. A .zip holds up to 4 GB and 65534 files.");
    }
    memset(h, 0, sizeof h);
#define PUT(at, v, bytes) for (int i_ = 0; i_ < (bytes); i_++) h[(at) + i_] = (uint8_t)((uint64_t)(v) >> (8 * i_))
    int64_t year = 1980;
    unsigned month = 1, day = 1, seconds = 0;
    if (modified > 0) { date_from(modified / 86400, &year, &month, &day); seconds = (unsigned)(modified % 86400); }
    if (year < 1980) { year = 1980; month = day = 1; seconds = 0; }
    if (year > 2107) year = 2107;
    /* The list's entry; the one in front of the data is its middle part. */
    PUT(0, 0x02014B50u, 4); PUT(4, 20, 2); PUT(6, 20, 2);
    PUT(8, 0x800, 2);                       /* names are UTF-8 */
    PUT(10, method, 2);
    PUT(12, seconds / 3600 << 11 | seconds / 60 % 60 << 5 | seconds % 60 / 2, 2);
    PUT(14, (year - 1980) << 9 | month << 5 | day, 2);
    PUT(16, crc32_add(0, data, size), 4);
    PUT(20, packed, 4); PUT(24, size, 4); PUT(28, n, 2);
    PUT(38, folder ? 0x10 : 0, 4); PUT(42, w->at, 4);
    df_out_bytes(&w->dir, h, 46);
    df_out_bytes(&w->dir, safe, n);
    static const uint8_t start[4] = {'P', 'K', 3, 4}, none[2] = {0, 0};
    if (w->dir.bad) w->why = NO_MEMORY;
    else if (!os_write(&w->file, start, 4) || !os_write(&w->file, h + 6, 24) || !os_write(&w->file, none, 2) || !os_write(&w->file, safe, n) ||
             (packed && !os_write(&w->file, method ? o.out : data, packed))) w->why = NOT_WRITTEN;
    free(o.out);
    pool_free(safe);
    if (w->why) FAIL(w->why);
    w->at += 30 + n + packed;
    w->count++;
    return 1;
}

int archive_add_data(archive_writer_t* w, const char* name, const void* data, size_t size, const char** error) {
    return add_entry(w, name, (const uint8_t*)data, size, 0, 0, error);
}

typedef struct { archive_writer_t* w; const char* path, *name; const char** error; int depth, ok; } walk_t;
static int add_any(archive_writer_t* w, const char* path, const char* name, int depth, const char** error);
static int walk_one(void* data, const char* name) {
    walk_t* k = (walk_t*)data;
    size_t p = strlen(k->path), n = strlen(k->name), m = strlen(name);
    char* path = (char*)pool_alloc(p + m + 2), *inner = (char*)pool_alloc(n + m + 2);
    if (path && inner) {
        memcpy(path, k->path, p);
        if (p && path[p - 1] != '/') path[p++] = '/';
        memcpy(path + p, name, m + 1);
        memcpy(inner, k->name, n);
        inner[n] = '/';
        memcpy(inner + n + 1, name, m + 1);
        k->ok = !strcmp(path, k->w->part) || add_any(k->w, path, inner, k->depth + 1, k->error);
    } else { k->ok = 0; if (k->error) *k->error = NO_MEMORY; }
    pool_free(path);
    pool_free(inner);
    return k->ok;
}
static int add_any(archive_writer_t* w, const char* path, const char* name, int depth, const char** error) {
    if (os_is_folder(path)) {
        walk_t k = {w, path, name, error, depth, 1};
        if (depth > 32) FAIL("The folders are nested too deeply.");
        if (!add_entry(w, name, NULL, 0, 1, 0, error)) return 0;
        if (!os_list(path, walk_one, &k) && k.ok) FAIL("A folder could not be read.");
        return k.ok;
    }
    size_t size;
    uint8_t* data = os_load(path, LARGEST, &size, error);
    if (!data) return 0;
    int ok = add_entry(w, name, data, size, 0, os_modified(path), error);
    free(data);
    return ok;
}
int archive_add(archive_writer_t* w, const char* path, const char* name, const char** error) { return add_any(w, path, name, 0, error); }

void archive_watch(archive_writer_t* w, archive_progress_t progress, void* data) { if (w) { w->progress = progress; w->progress_data = data; } }
int archive_finish(archive_writer_t* w, const char** error) {
    uint8_t h[22];
    if (!w) return 0;
    memset(h, 0, sizeof h);
    PUT(0, 0x06054B50u, 4); PUT(8, w->count, 2); PUT(10, w->count, 2); PUT(12, w->dir.len, 4); PUT(16, w->at, 4);
    if (!w->why && ((w->dir.len && !os_write(&w->file, w->dir.out, w->dir.len)) || !os_write(&w->file, h, 22))) w->why = NOT_WRITTEN;
    const char* why = w->why;
    if (!os_close(&w->file) && !why) why = NOT_WRITTEN;
    if (!why && !os_rename(w->part, w->path)) why = NOT_WRITTEN;
    if (why) os_delete(w->part);
    free(w->dir.out);
    free(w);
    if (why) FAIL(why);
    return 1;
}

void archive_cancel(archive_writer_t* w) {
    if (!w) return;
    os_close(&w->file);
    os_delete(w->part);
    free(w->dir.out);
    free(w);
}
