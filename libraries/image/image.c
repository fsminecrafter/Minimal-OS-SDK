/* image.slib - see include/slib/image.h. */
#include "decode.h"
#include "mosmedia.h"

static const char NOT_KNOWN[] = "This is not a picture that can be opened. PNG, JPEG, GIF, BMP and IMG can.";

static uint32_t le32(const uint8_t* p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint32_t le16(const uint8_t* p) { return p[0] | (uint32_t)p[1] << 8; }

static image_t* wrap(uint32_t* pixels, int w, int h, int alpha) {
    image_t* image = pixels ? (image_t*)malloc(sizeof *image) : NULL;
    if (!image) { free(pixels); return NULL; }
    image->width = w; image->height = h; image->has_alpha = alpha; image->pixels = pixels;
    return image;
}

image_t* image_new(int w, int h) {
    if (w < 1 || h < 1 || (uint64_t)w * (uint64_t)h > IMAGE_MAX_PIXELS) return NULL;
    return wrap((uint32_t*)calloc((size_t)w * (size_t)h, 4), w, h, 1);
}

void image_free(image_t* image) {
    if (!image) return;
    free(image->pixels);
    free(image);
}
void image_free_data(void* data) { free(data); }

/* -------------------------------------------------------------------- BMP */

/* A colour channel given by a mask, as 0..255. */
static uint32_t channel(uint32_t v, uint32_t mask) {
    if (!mask) return 0;
    unsigned shift = (unsigned)__builtin_ctz(mask);
    uint32_t most = mask >> shift;
    return (uint32_t)((uint64_t)((v & mask) >> shift) * 255u / most);
}

static uint32_t* bmp_decode(const uint8_t* d, size_t n, int* out_w, int* out_h, int* alpha, const char** why) {
    *why = "This BMP picture is damaged.";
    if (n < 54) return NULL;
    uint32_t start = le32(d + 10), head = le32(d + 14), bits = le16(d + 28), packing = le32(d + 30), colours = le32(d + 46);
    int64_t w = (int32_t)le32(d + 18), h = (int32_t)le32(d + 22);
    int down = h < 0;
    uint32_t mask[4] = {0x00FF0000u, 0x0000FF00u, 0x000000FFu, 0}, table[256];
    if (down) h = -h;
    if (head < 40 || head > n - 14 || w < 1 || h < 1 || w > 65535 || h > 65535) return NULL;
    if ((uint64_t)(w * h) > IMAGE_MAX_PIXELS) { *why = TOO_LARGE; return NULL; }
    if (bits == 16) { mask[0] = 0x7C00; mask[1] = 0x3E0; mask[2] = 0x1F; }
    if (packing == 3 || packing == 6) {
        if (n < 70 || (bits != 16 && bits != 32)) return NULL;
        for (int i = 0; i < 3; i++) mask[i] = le32(d + 54 + 4 * i);
        if (head >= 56) mask[3] = le32(d + 66);
    } else if (bits == 32) mask[3] = 0xFF000000u;       /* often there, often all 0: see below */
    if (packing != 0 && packing != 3 && packing != 6 && !(packing == 1 && bits == 8) && !(packing == 2 && bits == 4)) {
        *why = "This kind of BMP picture can't be opened.";
        return NULL;
    }
    if (bits != 1 && bits != 4 && bits != 8 && bits != 16 && bits != 24 && bits != 32) return NULL;
    if (bits <= 8) {
        uint32_t most = 1u << bits;
        if (!colours || colours > most) colours = most;
        for (uint32_t i = 0; i < 256; i++) {
            size_t at = 14u + head + 4u * i;
            table[i] = i < colours && at + 4 <= n ? 0xFF000000u | (le32(d + at) & 0xFFFFFFu) : 0xFF000000u;
        }
    }
    uint32_t* px = (uint32_t*)calloc((size_t)(w * h), 4);
    if (!px) { *why = NO_MEMORY; return NULL; }
    uint32_t seen = 0;
    if (packing == 1 || packing == 2) {                 /* run lengths */
        size_t at = start;
        int64_t x = 0, y = 0;
        while (at + 2 <= n && y < h) {
            unsigned count = d[at], v = d[at + 1];
            at += 2;
            if (count) {
                for (unsigned i = 0; i < count && x < w; i++, x++)
                    px[(h - 1 - y) * w + x] = table[packing == 1 ? v : i & 1 ? v & 15 : v >> 4];
            } else if (v == 0) { x = 0; y++; }
            else if (v == 1) break;
            else if (v == 2) { if (at + 2 > n) break; x += d[at]; y += d[at + 1]; at += 2; }
            else {
                size_t bytes = packing == 1 ? v : (v + 1) / 2;
                if (bytes > n - at) break;
                for (unsigned i = 0; i < v; i++, x++) {
                    unsigned c = packing == 1 ? d[at + i] : i & 1 ? d[at + i / 2] & 15u : d[at + i / 2] >> 4;
                    if (x < w) px[(h - 1 - y) * w + x] = table[c];
                }
                at += (bytes + 1) & ~(size_t)1;
            }
        }
        for (int64_t i = 0; i < w * h; i++) if (!px[i]) px[i] = table[0];
    } else {
        size_t row = ((size_t)w * bits + 31) / 32 * 4;
        for (int64_t y = 0; y < h; y++) {
            size_t at = start + (size_t)y * row;
            uint32_t* out = px + (down ? y : h - 1 - y) * w;
            if (at > n || row > n - at) {
                if (!y) { free(px); return NULL; }
                break;                                  /* cut off: show what is there */
            }
            const uint8_t* s = d + at;
            for (int64_t x = 0; x < w; x++) {
                if (bits <= 8) out[x] = table[s[(size_t)x * bits / 8] >> (8 - bits - (size_t)x * bits % 8) & ((1u << bits) - 1u)];
                else if (bits == 24) out[x] = 0xFF000000u | s[x * 3 + 2] << 16 | s[x * 3 + 1] << 8 | s[x * 3];
                else {
                    uint32_t v = bits == 16 ? le16(s + x * 2) : le32(s + x * 4);
                    uint32_t a = mask[3] ? channel(v, mask[3]) : 255u;
                    seen |= a;
                    out[x] = argb(a, channel(v, mask[0]), channel(v, mask[1]), channel(v, mask[2]));
                }
            }
        }
        if (bits >= 16 && bits != 24 && !seen) for (int64_t i = 0; i < w * h; i++) px[i] |= 0xFF000000u;
    }
    *out_w = (int)w; *out_h = (int)h;
    *alpha = bits >= 16 && bits != 24 && mask[3] && seen;
    return px;
}

/* ---------------------------------------------------- photos on their side */

/* How a JPEG's camera was held (Exif orientation, 1 to 8). */
static int jpeg_turned(const uint8_t* d, size_t n) {
    for (size_t at = 2; at + 4 <= n && d[at] == 0xFF;) {
        unsigned mark = d[at + 1];
        size_t len = (size_t)d[at + 2] << 8 | d[at + 3];
        if (mark == 0xDA || len < 2 || len > n - at - 2) return 1;
        const uint8_t* t = d + at + 10;                 /* after FF E1 length "Exif" 0 0 */
        if (mark == 0xE1 && len >= 8 + 8 + 2 && !memcmp(d + at + 4, "Exif\0", 6)) {
            size_t size = len - 8;
            int big = t[0] == 'M';
#define EX16(p) (big ? (uint32_t)(p)[0] << 8 | (p)[1] : le16(p))
            size_t ifd = big ? be32(t + 4) : le32(t + 4);
            if (ifd > size - 2) return 1;
            unsigned count = EX16(t + ifd);
            for (size_t e = ifd + 2; count-- && e + 12 <= size; e += 12)
                if (EX16(t + e) == 0x112) { unsigned v = EX16(t + e + 8); return v >= 1 && v <= 8 ? (int)v : 1; }
            return 1;
        }
        at += 2 + len;
    }
    return 1;
}

static uint32_t* turn(uint32_t* px, int* w, int* h, int how) {
    if (how < 2) return px;
    const int sw = *w, sh = *h, dw = how > 4 ? sh : sw, dh = how > 4 ? sw : sh;
    uint32_t* out = (uint32_t*)malloc((size_t)sw * (size_t)sh * 4u);
    if (!out) return px;
    for (int y = 0; y < dh; y++)
        for (int x = 0; x < dw; x++) {
            int u = how > 4 ? y : x, v = how > 4 ? x : y;
            if (how == 2 || how == 3 || how == 7 || how == 8) u = sw - 1 - u;
            if (how == 3 || how == 4 || how == 6 || how == 7) v = sh - 1 - v;
            out[(size_t)y * (size_t)dw + (size_t)x] = px[(size_t)v * (size_t)sw + (size_t)u];
        }
    free(px);
    *w = dw; *h = dh;
    return out;
}

/* ------------------------------------------------------------------- open */

image_t* image_decode(const void* data, size_t size, const char** error) {
    const uint8_t* d = (const uint8_t*)data;
    const char* why = NOT_KNOWN;
    int w = 0, h = 0, alpha = 0;
    uint32_t* px = NULL;
    mimg_info_t info;
    if (size >= 8 && !memcmp(d, "\x89PNG\r\n\x1a\n", 8)) px = png_decode(d, size, &w, &h, &alpha, &why);
    else if (size >= 3 && d[0] == 0xFF && d[1] == 0xD8 && d[2] == 0xFF) {
        px = jpeg_decode(d, size, &w, &h, &alpha, &why);
        if (px) px = turn(px, &w, &h, jpeg_turned(d, size));
    }
    else if (size >= 6 && (!memcmp(d, "GIF87a", 6) || !memcmp(d, "GIF89a", 6))) px = gif_decode(d, size, &w, &h, &alpha, &why);
    else if (size >= 2 && d[0] == 'B' && d[1] == 'M') px = bmp_decode(d, size, &w, &h, &alpha, &why);
    else if (size >= 4 && !memcmp(d, "MIMG", 4)) {
        why = "This IMG picture is damaged.";
        if (mimg_info(d, size, &info)) {
            if ((uint64_t)info.width * info.height > IMAGE_MAX_PIXELS) FAIL(TOO_LARGE);
            if (!(px = (uint32_t*)malloc((size_t)info.width * info.height * 4u))) FAIL(NO_MEMORY);
            if (!mimg_decode(d, size, px, info.width)) { free(px); px = NULL; }
            w = (int)info.width; h = (int)info.height; alpha = info.alpha || info.vector;
        }
    }
    else if (size >= 12 && !memcmp(d, "RIFF", 4) && !memcmp(d + 8, "WEBP", 4)) why = "WebP pictures can't be opened yet.";
    if (!px) FAIL(why);
    image_t* image = wrap(px, w, h, alpha);
    if (!image) FAIL(NO_MEMORY);
    return image;
}

image_t* image_load(const char* path, const char** error) {
    size_t size;
    uint8_t* data = os_load(path, 256u << 20, &size, error);
    if (!data) return NULL;
    image_t* image = image_decode(data, size, error);
    free(data);
    return image;
}

/* Does the name end in this (".png")? Capitals don't matter. */
static int ends(const char* name, const char* end) {
    size_t n = strlen(name), m = strlen(end);
    if (n <= m) return 0;
    for (size_t i = 0; i < m; i++) {
        char c = name[n - m + i];
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        if (c != end[i]) return 0;
    }
    return 1;
}

int image_known_name(const char* path) {
    static const char kinds[][6] = {".png", ".jpg", ".jpeg", ".gif", ".bmp", ".img"};
    for (size_t i = 0; path && i < sizeof kinds / sizeof *kinds; i++) if (ends(path, kinds[i])) return 1;
    return 0;
}

/* ----------------------------------------------------------------- resize */

/* The share of each source pixel in one of the new ones, in 1/65536: an
 * average when it gets smaller, a mix of two when it gets larger. */
static int span(int at, int from, int to, int64_t* first, int64_t* start, int64_t* end) {
    if (to < from) {
        *start = (int64_t)at * from * 65536 / to;
        *end = (int64_t)(at + 1) * from * 65536 / to;
    } else {
        *start = ((int64_t)(2 * at + 1) * from * 65536 / to - 65536) / 2;
        *end = *start + 65536;
    }
    *first = *start >> 16;
    return (int)((*end + 65535) >> 16) - (int)*first;
}

/* One direction; the picture comes out turned (columns become rows). */
static uint32_t* scale(const uint32_t* px, int w, int h, int to) {
    uint32_t* out = (uint32_t*)malloc((size_t)to * (size_t)h * 4u);
    if (!out) return NULL;
    for (int x = 0; x < to; x++) {
        int64_t first, start, end;
        int n = span(x, w, to, &first, &start, &end);
        for (int y = 0; y < h; y++) {
            const uint32_t* row = px + (size_t)y * (size_t)w;
            uint64_t a = 0, r = 0, g = 0, b = 0, total = 0;
            for (int i = 0; i < n; i++) {
                int64_t p = first + i, s0 = p * 65536, s1 = s0 + 65536;
                uint64_t part = (uint64_t)((s1 < end ? s1 : end) - (s0 > start ? s0 : start));
                uint32_t c = row[p < 0 ? 0 : p >= w ? w - 1 : p];
                uint64_t ca = (uint64_t)(c >> 24) * part;
                total += part;
                a += ca;                                /* see-through pixels lend no colour */
                r += (c >> 16 & 255u) * ca; g += (c >> 8 & 255u) * ca; b += (c & 255u) * ca;
            }
            out[(size_t)x * (size_t)h + (size_t)y] = !a ? 0 :
                argb((uint32_t)((a + total / 2) / total), (uint32_t)((r + a / 2) / a), (uint32_t)((g + a / 2) / a), (uint32_t)((b + a / 2) / a));
        }
    }
    return out;
}

image_t* image_resize(const image_t* image, int w, int h) {
    if (!image || w < 1 || h < 1 || (uint64_t)w * (uint64_t)h > IMAGE_MAX_PIXELS || (uint64_t)w * (uint64_t)image->height > IMAGE_MAX_PIXELS) return NULL;
    uint32_t* half = scale(image->pixels, image->width, image->height, w);
    uint32_t* full = half ? scale(half, image->height, w, h) : NULL;
    free(half);
    return wrap(full, w, h, image->has_alpha);
}

/* ------------------------------------------------------------------- save */

static void put_be32(uint8_t* p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static void put_le32(uint8_t* p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

static void png_part(df_out* o, const char* type, const uint8_t* data, size_t n) {
    uint8_t b[8];
    put_be32(b, (uint32_t)n);
    memcpy(b + 4, type, 4);
    df_out_bytes(o, b, 8);
    df_out_bytes(o, data, n);
    put_be32(b, crc32_add(crc32_add(0, type, 4), data, n));
    df_out_bytes(o, b, 4);
}

void* image_encode_png(const image_t* image, size_t* size, const char** error) {
    const int w = image->width, h = image->height, ch = image->has_alpha ? 4 : 3;
    const size_t row = (size_t)w * (size_t)ch;
    uint8_t* raw = (uint8_t*)malloc((row + 1) * (size_t)h);
    uint8_t* tries = (uint8_t*)calloc(7, row + 4);      /* the line, the one above, and it in the 5 ways PNG has */
    uint8_t head[13] = {0}, b[4];
    df_out z, o;
    memset(&z, 0, sizeof z);
    memset(&o, 0, sizeof o);
    if (!raw || !tries) { free(raw); free(tries); FAIL(NO_MEMORY); }
    uint8_t* line = tries, *above = tries + row + 4;    /* each has 4 zero bytes in front */
    for (int y = 0; y < h; y++) {
        const uint32_t* px = image->pixels + (size_t)y * (size_t)w;
        for (int x = 0; x < w; x++) {
            uint8_t* p = line + 4 + x * ch;
            p[0] = (uint8_t)(px[x] >> 16); p[1] = (uint8_t)(px[x] >> 8); p[2] = (uint8_t)px[x];
            if (ch == 4) p[3] = (uint8_t)(px[x] >> 24);
        }
        uint64_t least = ~0ull;
        int best = 0;
        for (int f = 0; f < 5; f++) {
            uint8_t* t = tries + (size_t)(2 + f) * (row + 4);
            uint64_t sum = 0;
            for (size_t i = 0; i < row; i++) {
                int v = line[4 + i], a = i >= (size_t)ch ? line[4 + i - (size_t)ch] : 0, u = above[4 + i], c = i >= (size_t)ch ? above[4 + i - (size_t)ch] : 0;
                t[i] = (uint8_t)(f == 0 ? v : f == 1 ? v - a : f == 2 ? v - u : f == 3 ? v - (a + u) / 2 : v - paeth(a, u, c));
                sum += t[i] < 128 ? t[i] : 256u - t[i];
            }
            if (sum < least) { least = sum; best = f; }
        }
        uint8_t* out = raw + (size_t)y * (row + 1);
        out[0] = (uint8_t)best;
        memcpy(out + 1, tries + (size_t)(2 + best) * (row + 4), row);
        uint8_t* swap = line; line = above; above = swap;
    }
    free(tries);
    df_out_bytes(&z, "\x78\x9C", 2);
    df_pack(&z, raw, (row + 1) * (size_t)h);
    put_be32(b, adler32_of(raw, (row + 1) * (size_t)h));
    free(raw);
    df_out_bytes(&z, b, 4);
    df_out_bytes(&o, "\x89PNG\r\n\x1a\n", 8);
    put_be32(head, (uint32_t)w);
    put_be32(head + 4, (uint32_t)h);
    head[8] = 8; head[9] = ch == 4 ? 6 : 2;
    png_part(&o, "IHDR", head, 13);
    png_part(&o, "IDAT", z.out, z.len);
    png_part(&o, "IEND", NULL, 0);
    free(z.out);
    if (z.bad || o.bad) { free(o.out); FAIL(NO_MEMORY); }
    *size = o.len;
    return o.out;
}

static uint8_t* encode_bmp(const image_t* image, size_t* size) {
    const size_t w = (size_t)image->width, h = (size_t)image->height;
    const size_t bytes = image->has_alpha ? 4 : 3, row = (w * bytes + 3) / 4 * 4, head = image->has_alpha ? 14 + 108 : 54;
    uint8_t* d = (uint8_t*)calloc(1, *size = head + row * h);
    if (!d) return NULL;
    d[0] = 'B'; d[1] = 'M';
    put_le32(d + 2, (uint32_t)*size);
    put_le32(d + 10, (uint32_t)head);
    put_le32(d + 14, (uint32_t)head - 14);
    put_le32(d + 18, (uint32_t)w);
    put_le32(d + 22, (uint32_t)h);
    d[26] = 1; d[28] = (uint8_t)(bytes * 8);
    if (image->has_alpha) {
        d[30] = 3;
        put_le32(d + 54, 0xFF0000u); put_le32(d + 58, 0xFF00u); put_le32(d + 62, 0xFFu); put_le32(d + 66, 0xFF000000u);
        memcpy(d + 70, "BGRs", 4);
    }
    put_le32(d + 34, (uint32_t)(row * h));
    for (size_t y = 0; y < h; y++)
        for (size_t x = 0; x < w; x++) {
            uint32_t c = image->pixels[(h - 1 - y) * w + x];
            for (size_t i = 0; i < bytes; i++) d[head + y * row + x * bytes + i] = (uint8_t)(c >> (8 * i));
        }
    return d;
}

int image_save(const image_t* image, const char* path, const char** error) {
    size_t size = 0;
    uint8_t* data;
    if (!image || !path) FAIL(NOT_WRITTEN);
    if (ends(path, ".png")) {
        if (!(data = (uint8_t*)image_encode_png(image, &size, error))) return 0;
    } else if (ends(path, ".bmp")) data = encode_bmp(image, &size);
    else if (ends(path, ".img")) {
        uint32_t w = (uint32_t)image->width, h = (uint32_t)image->height;
        size_t most = mimg_encode_bound(w, h);
        data = (uint8_t*)malloc(most);
        if (data && !(size = mimg_encode(image->pixels, w, h, w, image->has_alpha != 0, data, most))) { free(data); FAIL(TOO_LARGE); }
    } else FAIL("Pictures can be saved as .png, .bmp or .img.");
    if (!data) FAIL(NO_MEMORY);
    int ok = os_save(path, data, size, error);
    free(data);
    return ok;
}
