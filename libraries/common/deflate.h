/* Deflate (RFC 1951): what zip, gzip and PNG are packed with. */
#ifndef SLIB_COMMON_DEFLATE_H
#define SLIB_COMMON_DEFLATE_H
#include "os.h"

UNUSED static uint32_t crc32_add(uint32_t crc, const void* data, size_t n) {
    static uint32_t table[256];
    const uint8_t* p = (const uint8_t*)data;
    if (!table[1])
        for (uint32_t i = 256; i-- > 0;) {       /* table[1] last: it says that the table is there */
            uint32_t c = i;
            for (int k = 0; k < 8; k++) c = c >> 1 ^ (c & 1u ? 0xEDB88320u : 0);
            table[i] = c;
        }
    crc = ~crc;
    while (n--) crc = crc >> 8 ^ table[(crc ^ *p++) & 255u];
    return ~crc;
}

UNUSED static uint32_t adler32_of(const uint8_t* p, size_t n) {
    uint32_t a = 1, b = 0;
    while (n) {
        size_t part = n < 5552 ? n : 5552;
        n -= part;
        while (part--) { a += *p++; b += a; }
        a %= 65521u; b %= 65521u;
    }
    return b << 16 | a;
}

static const uint16_t df_lbase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
static const uint8_t df_lbits[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
static const uint16_t df_dbase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
static const uint8_t df_dbits[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
static const uint8_t df_order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};

/* ---------------------------------------------------------------- unpack */

#define DF_FAST 10
typedef struct {
    uint16_t fast[1 << DF_FAST];                /* symbol << 4 | length; 0: a longer code */
    uint16_t count[16], symbol[288];
} df_huff;

typedef struct {
    const uint8_t* in;
    size_t size, pos, over;                     /* over: zero bytes made up after the end */
    uint64_t bits;
    unsigned have;
    uint8_t* out;
    size_t len, cap, max;                       /* max: the most it may become */
    int fixed;                                  /* out is the caller's: don't grow it */
    int bad;                                    /* 1 damaged, 2 larger than max, 3 no memory */
} df_in;

UNUSED static unsigned df_reverse(unsigned v, unsigned n) {
    unsigned r = 0;
    while (n--) { r = r << 1 | (v & 1u); v >>= 1; }
    return r;
}

/* 0 when the lengths are no code. A single code may be incomplete. */
UNUSED static int df_make(df_huff* h, const uint8_t* length, unsigned n) {
    uint16_t at[16], code[16];
    int left = 1;
    memset(h, 0, sizeof *h);
    for (unsigned i = 0; i < n; i++) h->count[length[i]]++;
    unsigned used = n - h->count[0];
    h->count[0] = 0;
    at[0] = code[0] = 0;
    for (unsigned l = 1; l < 16; l++) {
        left = left * 2 - h->count[l];
        if (left < 0) return 0;
        at[l] = (uint16_t)(at[l - 1] + h->count[l - 1]);
        code[l] = (uint16_t)((code[l - 1] + h->count[l - 1]) << 1);
    }
    if (left && used > 1) return 0;
    for (unsigned i = 0; i < n; i++) {
        unsigned l = length[i];
        if (!l) continue;
        h->symbol[at[l]++] = (uint16_t)i;
        unsigned c = code[l]++;
        if (l <= DF_FAST)
            for (unsigned k = df_reverse(c, l); k < 1u << DF_FAST; k += 1u << l) h->fast[k] = (uint16_t)(i << 4 | l);
    }
    return 1;
}

UNUSED static void df_fill(df_in* s) {
    while (s->have <= 56) {
        if (s->pos < s->size) s->bits |= (uint64_t)s->in[s->pos++] << s->have;
        else if (++s->over > 16) s->bad = 1;
        s->have += 8;
    }
}
UNUSED static unsigned df_take(df_in* s, unsigned n) {      /* n <= 16, after df_fill */
    unsigned v = (unsigned)(s->bits & ((1u << n) - 1u));
    s->bits >>= n;
    s->have -= n;
    return v;
}
UNUSED static int df_symbol(df_in* s, const df_huff* h) {
    unsigned f = h->fast[s->bits & ((1u << DF_FAST) - 1u)];
    if (f) { df_take(s, f & 15u); return (int)(f >> 4); }
    int code = 0, first = 0, index = 0;
    for (unsigned l = 1; l < 16; l++) {
        code |= (int)(s->bits >> (l - 1) & 1u);
        int count = h->count[l];
        if (code - count < first) { df_take(s, l); return h->symbol[index + code - first]; }
        index += count;
        first = (first + count) << 1;
        code <<= 1;
    }
    s->bad = 1;
    return -1;
}
UNUSED static int df_room(df_in* s, size_t more) {
    if (more <= s->cap - s->len) return 1;
    size_t cap = s->cap ? s->cap : 65536;
    while (cap - s->len < more && cap < s->max) cap *= 2;
    if (cap > s->max) cap = s->max;
    if (!s->fixed && (cap > s->cap || !s->out)) {
        uint8_t* bigger = (uint8_t*)realloc(s->out, cap + 1);
        if (!bigger) { s->bad = 3; return 0; }
        s->out = bigger;
        s->cap = cap;
    }
    if (more <= s->cap - s->len) return 1;
    s->bad = 2;
    return 0;
}

/* Unpacks s->in into s->out. 1 when it worked; s->pos is then just after it. */
UNUSED static int df_unpack(df_in* s) {
    df_huff lit, dist;
    uint8_t length[320];
    unsigned last;
    do {
        df_fill(s);
        last = df_take(s, 1);
        unsigned type = df_take(s, 2);
        if (type == 3) { s->bad = 1; return 0; }
        if (!type) {
            df_take(s, s->have & 7u);
            df_fill(s);
            unsigned n = df_take(s, 16), m = df_take(s, 16);
            if (n != (~m & 0xFFFFu) || s->over > s->have / 8) { s->bad = 1; return 0; }
            s->pos -= s->have / 8 - s->over;
            s->have = 0; s->bits = 0; s->over = 0;
            if (n > s->size - s->pos) { s->bad = 1; return 0; }
            if (!df_room(s, n)) return 0;
            if (n) memcpy(s->out + s->len, s->in + s->pos, n);
            s->len += n;
            s->pos += n;
            continue;
        }
        if (type == 1) {
            for (int i = 0; i < 288; i++) length[i] = (uint8_t)(i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8);
            df_make(&lit, length, 288);
            memset(length, 5, 32);
            df_make(&dist, length, 32);
        } else {
            unsigned nl = df_take(s, 5) + 257, nd = df_take(s, 5) + 1, nc = df_take(s, 4) + 4, i = 0;
            if (nl > 286 || nd > 30) { s->bad = 1; return 0; }
            memset(length, 0, 19);
            for (; i < nc; i++) { df_fill(s); length[df_order[i]] = (uint8_t)df_take(s, 3); }
            if (!df_make(&lit, length, 19)) { s->bad = 1; return 0; }
            for (i = 0; i < nl + nd;) {
                df_fill(s);
                int c = df_symbol(s, &lit);
                if (s->bad) return 0;
                if (c < 16) { length[i++] = (uint8_t)c; continue; }
                if (c == 16 && !i) { s->bad = 1; return 0; }
                uint8_t v = c == 16 ? length[i - 1] : 0;
                unsigned n = c == 16 ? 3 + df_take(s, 2) : c == 17 ? 3 + df_take(s, 3) : 11 + df_take(s, 7);
                if (n > nl + nd - i) { s->bad = 1; return 0; }
                while (n--) length[i++] = v;
            }
            if (!length[256] || !df_make(&dist, length + nl, nd) || !df_make(&lit, length, nl)) { s->bad = 1; return 0; }
        }
        for (;;) {
            df_fill(s);
            int c = df_symbol(s, &lit);
            if (s->bad) return 0;
            if (c == 256) break;
            if (!df_room(s, 258) && s->bad != 2) return 0;
            if (c < 256) {
                if (s->len == s->cap) return 0;
                s->bad = 0;
                s->out[s->len++] = (uint8_t)c;
                continue;
            }
            s->bad = 0;
            if (c > 285) { s->bad = 1; return 0; }
            unsigned n = df_lbase[c - 257] + df_take(s, df_lbits[c - 257]);
            int d = df_symbol(s, &dist);
            if (s->bad || d > 29) { s->bad = 1; return 0; }
            size_t back = df_dbase[d] + df_take(s, df_dbits[d]);
            if (back > s->len) { s->bad = 1; return 0; }
            if (n > s->cap - s->len) { s->bad = 2; return 0; }
            uint8_t* to = s->out + s->len;
            const uint8_t* from = to - back;
            s->len += n;
            while (n--) *to++ = *from++;
        }
    } while (!last);
    if (s->over > s->have / 8) { s->bad = 1; return 0; }
    s->pos -= s->have / 8 - s->over;
    return 1;
}

/* ------------------------------------------------------------------ pack */

typedef struct {
    uint8_t* out;
    size_t len, cap;
    uint64_t bits;
    unsigned have;
    int bad;
} df_out;

UNUSED static int df_out_room(df_out* o, size_t more) {
    if (more <= o->cap - o->len) return 1;
    size_t cap = o->cap ? o->cap * 2 : 65536;
    while (cap - o->len < more) cap *= 2;
    uint8_t* bigger = (uint8_t*)realloc(o->out, cap);
    if (!bigger) { o->bad = 1; return 0; }
    o->out = bigger;
    o->cap = cap;
    return 1;
}
UNUSED static void df_out_bytes(df_out* o, const void* data, size_t n) {
    if (!n || !df_out_room(o, n)) return;
    memcpy(o->out + o->len, data, n);
    o->len += n;
}
UNUSED static void df_put(df_out* o, unsigned v, unsigned n) {
    o->bits |= (uint64_t)v << o->have;
    o->have += n;
    while (o->have >= 8) {
        if (!df_out_room(o, 1)) { o->have = 0; return; }
        o->out[o->len++] = (uint8_t)o->bits;
        o->bits >>= 8;
        o->have -= 8;
    }
}

/* Code lengths of at most `limit` bits for how often each symbol is used. */
UNUSED static void df_lengths(const uint32_t* used, unsigned n, unsigned limit, uint8_t* length) {
    uint32_t count[288];
    uint16_t order[288], up[576];
    uint32_t weight[576];
    memcpy(count, used, n * sizeof *count);
    for (;;) {
        unsigned m = 0, deepest = 0;
        memset(length, 0, n);
        for (unsigned i = 0; i < n; i++) if (count[i]) order[m++] = (uint16_t)i;
        if (m < 2) {                            /* a code needs two symbols */
            if (m) length[order[0]] = 1;
            length[m && !order[0] ? 1 : 0] = 1;
            return;
        }
        for (unsigned gap = m / 2; gap; gap /= 2)
            for (unsigned i = gap; i < m; i++) {
                uint16_t v = order[i];
                unsigned j = i;
                for (; j >= gap && count[order[j - gap]] > count[v]; j -= gap) order[j] = order[j - gap];
                order[j] = v;
            }
        for (unsigned i = 0; i < m; i++) weight[i] = count[order[i]];
        unsigned leaf = 0, node = m, end = m;
        for (; end < 2 * m - 1; end++) {
            weight[end] = 0;
            for (int k = 0; k < 2; k++) {
                unsigned pick = leaf < m && (node >= end || weight[leaf] <= weight[node]) ? leaf++ : node++;
                weight[end] += weight[pick];
                up[pick] = (uint16_t)end;
            }
        }
        uint8_t depth[576];
        depth[end - 1] = 0;
        for (unsigned i = end - 1; i-- > 0;) {
            depth[i] = (uint8_t)(depth[up[i]] + 1);
            if (i < m) { length[order[i]] = depth[i]; if (depth[i] > deepest) deepest = depth[i]; }
        }
        if (deepest <= limit) return;
        for (unsigned i = 0; i < n; i++) if (count[i]) count[i] = count[i] / 2 + 1;
    }
}
UNUSED static void df_codes(const uint8_t* length, unsigned n, uint16_t* code) {
    unsigned count[16] = {0}, next[16], c = 0;
    for (unsigned i = 0; i < n; i++) count[length[i]]++;
    count[0] = 0;
    for (unsigned l = 1; l < 16; l++) next[l] = c = (c + count[l - 1]) << 1;
    for (unsigned i = 0; i < n; i++) if (length[i]) code[i] = (uint16_t)df_reverse(next[length[i]]++, length[i]);
}

#define DF_TOKENS 32768u
#define DF_HASH 15
typedef struct {
    int32_t head[1 << DF_HASH], prev[32768];
    uint32_t token[DF_TOKENS];                  /* a byte, or 1 << 31 | (length - 3) << 16 | distance - 1 */
} df_work;

UNUSED static unsigned df_find(const uint16_t* base, unsigned n, unsigned v) {
    unsigned lo = 0, hi = n;
    while (hi - lo > 1) { unsigned mid = (lo + hi) / 2; if (base[mid] <= v) lo = mid; else hi = mid; }
    return lo;
}

UNUSED static void df_block(df_out* o, const uint32_t* token, unsigned n, const uint8_t* raw, size_t raw_size, unsigned last) {
    uint32_t lu[286] = {0}, du[30] = {0}, cu[19] = {0};
    uint8_t ll[288] = {0}, dl[32] = {0}, cl[19], all[320], run[320], extra[320];
    uint16_t lc[288] = {0}, dc[32] = {0}, cc[19] = {0};
    unsigned runs = 0;
    lu[256] = 1;
    for (unsigned i = 0; i < n; i++) {
        if (token[i] >> 31) { lu[257 + df_find(df_lbase, 29, (token[i] >> 16 & 255u) + 3u)]++; du[df_find(df_dbase, 30, (token[i] & 0xFFFFu) + 1u)]++; }
        else lu[token[i]]++;
    }
    df_lengths(lu, 286, 15, ll);
    df_lengths(du, 30, 15, dl);
    unsigned nl = 286, nd = 30, nc = 19;
    while (nl > 257 && !ll[nl - 1]) nl--;
    while (nd > 1 && !dl[nd - 1]) nd--;
    memcpy(all, ll, nl);
    memcpy(all + nl, dl, nd);
    for (unsigned i = 0; i < nl + nd;) {
        unsigned same = 1;
        while (i + same < nl + nd && all[i + same] == all[i]) same++;
        if (!all[i] && same >= 3) {
            if (same > 138) same = 138;
            run[runs] = same < 11 ? 17 : 18;
            extra[runs++] = (uint8_t)(same - (same < 11 ? 3 : 11));
        } else if (i && all[i] == all[i - 1] && same >= 3) {
            if (same > 6) same = 6;
            run[runs] = 16;
            extra[runs++] = (uint8_t)(same - 3);
        } else { same = 1; run[runs] = all[i]; extra[runs++] = 0; }
        i += same;
    }
    for (unsigned i = 0; i < runs; i++) cu[run[i]]++;
    df_lengths(cu, 19, 7, cl);
    while (nc > 4 && !cl[df_order[nc - 1]]) nc--;

    uint64_t size = 17 + 3 * nc;
    for (unsigned i = 0; i < 19; i++) size += (uint64_t)cu[i] * (cl[i] + (i == 16 ? 2u : i == 17 ? 3u : i == 18 ? 7u : 0u));
    for (unsigned i = 0; i < 286; i++) size += (uint64_t)lu[i] * (ll[i] + (i > 256 ? df_lbits[i - 257] : 0u));
    for (unsigned i = 0; i < 30; i++) size += (uint64_t)du[i] * (dl[i] + df_dbits[i]);
    if (size / 8 >= raw_size + 5 * (raw_size / 65535 + 1)) {    /* packing doesn't help */
        do {
            unsigned part = raw_size > 65535 ? 65535 : (unsigned)raw_size;
            raw_size -= part;
            df_put(o, last && !raw_size, 3);
            if (o->have) df_put(o, 0, 8 - o->have);
            df_put(o, part, 16);
            df_put(o, ~part & 0xFFFFu, 16);
            df_out_bytes(o, raw, part);
            raw += part;
        } while (raw_size);
        return;
    }
    df_codes(ll, 286, lc);
    df_codes(dl, 30, dc);
    df_codes(cl, 19, cc);
    df_put(o, last | 4u, 3);
    df_put(o, nl - 257, 5);
    df_put(o, nd - 1, 5);
    df_put(o, nc - 4, 4);
    for (unsigned i = 0; i < nc; i++) df_put(o, cl[df_order[i]], 3);
    for (unsigned i = 0; i < runs; i++) {
        df_put(o, cc[run[i]], cl[run[i]]);
        if (run[i] > 15) df_put(o, extra[i], run[i] == 16 ? 2 : run[i] == 17 ? 3 : 7);
    }
    for (unsigned i = 0; i < n; i++) {
        uint32_t t = token[i];
        if (!(t >> 31)) { df_put(o, lc[t], ll[t]); continue; }
        unsigned len = (t >> 16 & 255u) + 3u, back = (t & 0xFFFFu) + 1u, l = df_find(df_lbase, 29, len), d = df_find(df_dbase, 30, back);
        df_put(o, lc[257 + l], ll[257 + l]);
        df_put(o, len - df_lbase[l], df_lbits[l]);
        df_put(o, dc[d], dl[d]);
        df_put(o, back - df_dbase[d], df_dbits[d]);
    }
    df_put(o, lc[256], ll[256]);
}

/* Adds `size` bytes, packed, to o. o->bad when there was no memory. */
UNUSED static void df_pack(df_out* o, const uint8_t* in, size_t size) {
    df_work* w = (df_work*)malloc(sizeof *w);
    size_t at = 0, start = 0, hashed = 0;
    unsigned n = 0;
    if (!w || size > 0x7FFFFFFFu) { free(w); o->bad = 1; return; }
    for (unsigned i = 0; i < 1u << DF_HASH; i++) w->head[i] = -1;
#define DF_KEY(p) ((((uint32_t)in[p] | (uint32_t)in[(p) + 1] << 8 | (uint32_t)in[(p) + 2] << 16) * 0x9E3779B1u) >> (32 - DF_HASH))
    while (at < size) {
        unsigned best = 0;
        size_t best_at = 0, left = size - at;
        const unsigned longest = left < 258 ? (unsigned)left : 258;
        if (left >= 3) {
            int32_t p = w->head[DF_KEY(at)];
            for (int tries = 32; p >= 0 && at - (size_t)p <= 32768 && tries--; p = w->prev[p & 32767]) {
                if (best && in[(size_t)p + best] != in[at + best]) continue;
                unsigned l = 0;
                while (l < longest && in[(size_t)p + l] == in[at + l]) l++;
                if (l > best) { best = l; best_at = (size_t)p; if (l == longest) break; }
            }
        }
        if (best < 3) best = 1;
        w->token[n++] = best == 1 ? in[at] : 1u << 31 | (best - 3) << 16 | (uint32_t)(at - best_at - 1);
        at += best;
        for (; hashed < at && hashed + 2 < size; hashed++) {
            unsigned k = DF_KEY(hashed);
            w->prev[hashed & 32767] = w->head[k];
            w->head[k] = (int32_t)hashed;
        }
        if (n == DF_TOKENS && at < size) { df_block(o, w->token, n, in + start, at - start, 0); start = at; n = 0; }
    }
#undef DF_KEY
    df_block(o, w->token, n, in + start, at - start, 1);
    if (o->have) df_put(o, 0, 8 - o->have);
    free(w);
}

#endif
