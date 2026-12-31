/* json.slib - see include/slib/json.h. */
#include "slib/json.h"
#include "../common/alloc.h"

#define DEEPEST 256

struct json {
    json_type_t type;
    int whole;                              /* a number that fits `i` */
    int count, room;
    union { double d; int64_t i; char* text; json_t** items; } v;
    char** keys;                            /* of an object */
};

static char message[96];

static json_t* new_value(json_type_t type) {
    json_t* j = (json_t*)pool_alloc(sizeof *j);
    if (j) { memset(j, 0, sizeof *j); j->type = type; }
    return j;
}
void json_free(json_t* j) {
    if (!j) return;
    if (j->type == JSON_STRING) pool_free(j->v.text);
    if (j->type >= JSON_ARRAY) {
        for (int i = 0; i < j->count; i++) { json_free(j->v.items[i]); if (j->keys) pool_free(j->keys[i]); }
        pool_free(j->v.items);
        pool_free(j->keys);
    }
    pool_free(j);
}

/* ------------------------------------------------------------------ build */

json_t* json_object(void) { return new_value(JSON_OBJECT); }
json_t* json_array(void) { return new_value(JSON_ARRAY); }
json_t* json_new_null(void) { return new_value(JSON_NULL); }
json_t* json_new_bool(int on) { json_t* j = new_value(JSON_BOOL); if (j) j->v.i = on != 0; return j; }
json_t* json_new_int(int64_t n) { json_t* j = new_value(JSON_NUMBER); if (j) { j->v.i = n; j->whole = 1; } return j; }
json_t* json_new_number(double d) {
    if (d > -9007199254740993.0 && d < 9007199254740993.0 && (double)(int64_t)d == d && !(d == 0 && __builtin_signbit(d))) return json_new_int((int64_t)d);
    json_t* j = new_value(JSON_NUMBER);
    if (j) j->v.d = d;
    return j;
}
static json_t* string_of(char* text) {
    json_t* j = text ? new_value(JSON_STRING) : NULL;
    if (j) j->v.text = text;
    else pool_free(text);
    return j;
}
json_t* json_new_string(const char* s) { return s ? string_of(pool_text(s, strlen(s))) : json_new_null(); }

/* Takes value and key. */
static int append(json_t* j, char* key, json_t* value) {
    if (j->count == j->room) {
        int room = j->room ? j->room * 2 : 8;
        json_t** items = (json_t**)pool_realloc(j->v.items, (size_t)room * sizeof *items);
        if (items) j->v.items = items;
        char** keys = items && j->type == JSON_OBJECT ? (char**)pool_realloc(j->keys, (size_t)room * sizeof *keys) : NULL;
        if (keys) j->keys = keys;
        if (!items || (j->type == JSON_OBJECT && !keys)) { json_free(value); pool_free(key); return 0; }
        j->room = room;
    }
    if (j->type == JSON_OBJECT) j->keys[j->count] = key;
    j->v.items[j->count++] = value;
    return 1;
}
static int find(const json_t* j, const char* key) {
    if (j && j->type == JSON_OBJECT && key) for (int i = j->count; i-- > 0;) if (!strcmp(j->keys[i], key)) return i;
    return -1;
}
int json_set(json_t* j, const char* key, json_t* value) {
    if (!j || j->type != JSON_OBJECT || !key || !value) { json_free(value); return 0; }
    int i = find(j, key);
    if (i >= 0) { if (j->v.items[i] != value) json_free(j->v.items[i]); j->v.items[i] = value; return 1; }
    char* copy = pool_text(key, strlen(key));
    if (!copy) { json_free(value); return 0; }
    return append(j, copy, value);
}
int json_add(json_t* j, json_t* value) {
    if (!j || j->type != JSON_ARRAY || !value) { json_free(value); return 0; }
    return append(j, NULL, value);
}
void json_remove(json_t* j, int i) {
    if (!json_at(j, i)) return;
    json_free(j->v.items[i]);
    if (j->keys) pool_free(j->keys[i]);
    j->count--;
    for (; i < j->count; i++) { j->v.items[i] = j->v.items[i + 1]; if (j->keys) j->keys[i] = j->keys[i + 1]; }
}

/* -------------------------------------------------------------------- get */

json_type_t json_type(const json_t* j) { return j ? j->type : JSON_MISSING; }
const char* json_string(const json_t* j, const char* otherwise) { return j && j->type == JSON_STRING ? j->v.text : otherwise; }
double json_number(const json_t* j, double otherwise) { return !j || j->type != JSON_NUMBER ? otherwise : j->whole ? (double)j->v.i : j->v.d; }
int64_t json_int(const json_t* j, int64_t otherwise) {
    if (!j || j->type != JSON_NUMBER) return otherwise;
    if (j->whole) return j->v.i;
    return j->v.d >= 9223372036854775808.0 ? INT64_MAX : j->v.d <= -9223372036854775808.0 ? INT64_MIN : (int64_t)j->v.d;
}
int json_bool(const json_t* j, int otherwise) { return j && j->type == JSON_BOOL ? (int)j->v.i : otherwise; }
int json_count(const json_t* j) { return j && j->type >= JSON_ARRAY ? j->count : 0; }
json_t* json_at(const json_t* j, int i) { return i >= 0 && i < json_count(j) ? j->v.items[i] : NULL; }
json_t* json_get(const json_t* j, const char* key) { int i = find(j, key); return i < 0 ? NULL : j->v.items[i]; }
const char* json_key(const json_t* j, int i) { return json_at(j, i) && j->keys ? j->keys[i] : NULL; }

/* ---------------------------------------------------------------- numbers */

/* m * 10^e. The 64 bits of a long double leave the last digit of a double
 * right in all but very rare cases. */
static double times_ten(uint64_t m, int e) {
    static const long double up[] = {1e1L, 1e2L, 1e4L, 1e8L, 1e16L, 1e32L, 1e64L, 1e128L, 1e256L};
    long double v = (long double)m, p = 1;
    unsigned n = (unsigned)(e < 0 ? -e : e);
    if (!m || e < -400) return 0;
    if (e > 400) return __builtin_inf();
    for (int i = 0; i < 9; i++) if (n >> i & 1) p *= up[i];
    return (double)(e < 0 ? v / p : v * p);
}

/* Writes the shortest text that reads as the same number. */
static int number_text(double d, char* out) {
    char digits[24];
    int n = 0, e = 0;
    if (d != d || d - d != 0) { memcpy(out, "null", 5); return 4; }        /* JSON has no infinity */
    if (__builtin_signbit(d)) { out[n++] = '-'; d = -d; }
    if (d == 0) { out[n++] = '0'; out[n++] = '.'; out[n++] = '0'; out[n] = 0; return n; }
    /* e: how many digits stand before the point */
    long double v = d;
    static const long double step[] = {1e256L, 1e128L, 1e64L, 1e32L, 1e16L, 1e8L, 1e4L, 1e2L, 1e1L};
    for (int i = 0; i < 9; i++) if (v >= step[i]) { v /= step[i]; e += 256 >> i; }
    if (d < 1) for (int i = 0; i < 9; i++) if (v * step[i] < 10) { v *= step[i]; e -= 256 >> i; }
    e++;
    uint64_t m = 0;
    int count = 0;
    for (int want = 15; want <= 17; want++) {
        int shift = want - e;
        long double x = d, p = 1;
        for (int i = 0, k = shift < 0 ? -shift : shift; i < 9; i++) if (k >> (8 - i) & 1) p *= step[i];
        m = (uint64_t)((shift < 0 ? x / p : x * p) + 0.5L);
        count = want;
        if (times_ten(m, -shift) == d) break;
    }
    while (m && m % 10 == 0) { m /= 10; count--; }
    int len = 0;
    for (uint64_t k = m; k; k /= 10) len++;
    e += len - count;                       /* rounding up can make one more */
    for (int i = len; i-- > 0; m /= 10) digits[i] = (char)('0' + m % 10);
    if (e > 0 && e <= 17) {
        for (int i = 0; i < e; i++) out[n++] = i < len ? digits[i] : '0';
        out[n++] = '.';
        if (len <= e) out[n++] = '0';
        for (int i = e; i < len; i++) out[n++] = digits[i];
    } else if (e <= 0 && e > -5) {
        out[n++] = '0'; out[n++] = '.';
        for (int i = e; i < 0; i++) out[n++] = '0';
        for (int i = 0; i < len; i++) out[n++] = digits[i];
    } else {
        out[n++] = digits[0];
        if (len > 1) { out[n++] = '.'; for (int i = 1; i < len; i++) out[n++] = digits[i]; }
        out[n++] = 'e';
        e--;
        if (e < 0) { out[n++] = '-'; e = -e; }
        if (e >= 100) out[n++] = (char)('0' + e / 100);
        if (e >= 10) out[n++] = (char)('0' + e / 10 % 10);
        out[n++] = (char)('0' + e % 10);
    }
    out[n] = 0;
    return n;
}
static int int_text(int64_t v, char* out) {
    char d[24];
    int n = 0, k = 0;
    uint64_t u = v < 0 ? 0 - (uint64_t)v : (uint64_t)v;
    if (v < 0) out[n++] = '-';
    do d[k++] = (char)('0' + u % 10); while (u /= 10);
    while (k) out[n++] = d[--k];
    out[n] = 0;
    return n;
}

/* ------------------------------------------------------------------- read */

typedef struct { const char* s, *start, *end; const char* why; int depth; } reader;

static void space(reader* r) { while (r->s < r->end && (*r->s == ' ' || *r->s == '\n' || *r->s == '\r' || *r->s == '\t')) r->s++; }
static json_t* wrong(reader* r, const char* why) { if (!r->why) r->why = why; return NULL; }

static int hex4(reader* r, unsigned* out) {
    unsigned v = 0;
    if (r->end - r->s < 4) return 0;
    for (int i = 0; i < 4; i++) {
        char c = *r->s++;
        unsigned d = c >= '0' && c <= '9' ? (unsigned)(c - '0') : (c | 32) >= 'a' && (c | 32) <= 'f' ? (unsigned)((c | 32) - 'a' + 10) : 99;
        if (d > 15) return 0;
        v = v << 4 | d;
    }
    *out = v;
    return 1;
}

static char* read_string(reader* r) {
    const char* s = ++r->s;
    while (s < r->end && *s != '"') s += *s == '\\' && s + 1 < r->end ? 2 : 1;
    if (s >= r->end) { wrong(r, "a \" is missing"); return NULL; }
    char* out = (char*)pool_alloc((size_t)(s - r->s) + 1);
    size_t n = 0;
    if (!out) { wrong(r, "there is not enough memory"); return NULL; }
    while (*r->s != '"') {
        char c = *r->s++;
        if ((unsigned char)c < 32) { r->s--; wrong(r, "a \" is missing"); goto bad; }
        if (c != '\\') { out[n++] = c; continue; }
        c = *r->s++;
        const char* known = "\"\\/bfnrt", *is = "\"\\/\b\f\n\r\t";
        int k = 0;
        while (known[k] && known[k] != c) k++;
        if (known[k]) { out[n++] = is[k]; continue; }
        unsigned u, low;
        if (c != 'u' || !hex4(r, &u)) { wrong(r, "a \\ is followed by something unknown"); goto bad; }
        if (u >= 0xD800 && u < 0xDC00) {            /* two halves of one character */
            if (r->end - r->s >= 6 && r->s[0] == '\\' && r->s[1] == 'u') {
                r->s += 2;
                if (!hex4(r, &low)) { wrong(r, "a \\ is followed by something unknown"); goto bad; }
                if (low >= 0xDC00 && low < 0xE000) u = 0x10000 + ((u - 0xD800) << 10) + (low - 0xDC00);
                else { r->s -= 6; u = 0xFFFD; }
            } else u = 0xFFFD;
        } else if ((u >= 0xDC00 && u < 0xE000) || !u) u = 0xFFFD;
        if (u < 0x80) out[n++] = (char)u;
        else if (u < 0x800) { out[n++] = (char)(0xC0 | u >> 6); out[n++] = (char)(0x80 | (u & 63)); }
        else if (u < 0x10000) { out[n++] = (char)(0xE0 | u >> 12); out[n++] = (char)(0x80 | (u >> 6 & 63)); out[n++] = (char)(0x80 | (u & 63)); }
        else { out[n++] = (char)(0xF0 | u >> 18); out[n++] = (char)(0x80 | (u >> 12 & 63)); out[n++] = (char)(0x80 | (u >> 6 & 63)); out[n++] = (char)(0x80 | (u & 63)); }
    }
    r->s++;
    out[n] = 0;
    return out;
bad:
    pool_free(out);
    return NULL;
}

static int digit(const reader* r) { return r->s < r->end && *r->s >= '0' && *r->s <= '9'; }
static json_t* read_number(reader* r) {
    int minus = *r->s == '-', e = 0, whole = 1;
    uint64_t m = 0;
    r->s += minus;
    if (!digit(r)) return wrong(r, "this is not a value");
    if (*r->s == '0' && r->s + 1 < r->end && r->s[1] >= '0' && r->s[1] <= '9') return wrong(r, "a number can't start with 0");
    for (; digit(r); r->s++) {
        if (m < 1000000000000000000u) m = m * 10 + (uint64_t)(*r->s - '0');
        else { if (e < 100000) e++; whole = 0; }
    }
    if (r->s < r->end && *r->s == '.') {
        r->s++;
        whole = 0;
        if (!digit(r)) return wrong(r, "a number is not finished");
        for (; digit(r); r->s++) if (m < 1000000000000000000u) { m = m * 10 + (uint64_t)(*r->s - '0'); if (e > -100000) e--; }
    }
    if (r->s < r->end && (*r->s | 32) == 'e') {
        int down = 0, x = 0;
        r->s++;
        whole = 0;
        if (r->s < r->end && (*r->s == '+' || *r->s == '-')) down = *r->s++ == '-';
        if (!digit(r)) return wrong(r, "a number is not finished");
        for (; digit(r); r->s++) if (x < 100000) x = x * 10 + (*r->s - '0');
        e += down ? -x : x;
    }
    if (whole && m <= (uint64_t)INT64_MAX + (unsigned)minus && !(minus && !m)) return json_new_int(minus ? (int64_t)(0 - m) : (int64_t)m);
    double d = times_ten(m, e);
    json_t* j = new_value(JSON_NUMBER);
    if (j) j->v.d = minus ? -d : d;
    return j;
}

static json_t* read_value(reader* r) {
    space(r);
    if (r->s >= r->end) return wrong(r, "a value is missing");
    char c = *r->s;
    if (c == '"') return string_of(read_string(r));
    if (c == '-' || (c >= '0' && c <= '9')) return read_number(r);
    if (c == '{' || c == '[') {
        const char end = c == '{' ? '}' : ']';
        json_t* j = new_value(c == '{' ? JSON_OBJECT : JSON_ARRAY);
        if (!j) return NULL;
        if (++r->depth > DEEPEST) { wrong(r, "too many [ and { inside each other"); goto bad; }
        r->s++;
        space(r);
        if (r->s < r->end && *r->s == end) { r->s++; r->depth--; return j; }
        for (;;) {
            char* key = NULL;
            space(r);
            if (end == '}') {
                if (r->s >= r->end || *r->s != '"') { wrong(r, "a name in \" \" is missing"); goto bad; }
                if (!(key = read_string(r))) goto bad;
                space(r);
                if (r->s >= r->end || *r->s != ':') { pool_free(key); wrong(r, "a : is missing"); goto bad; }
                r->s++;
            }
            json_t* v = read_value(r);
            if (!v) { pool_free(key); goto bad; }
            int old = key && j->count < 64 ? find(j, key) : -1;     /* the last of two equal names counts: find() goes backwards */
            if (old >= 0) { json_free(j->v.items[old]); j->v.items[old] = v; pool_free(key); }
            else if (!append(j, key, v)) goto bad;
            space(r);
            if (r->s < r->end && *r->s == ',') { r->s++; continue; }
            if (r->s < r->end && *r->s == end) { r->s++; r->depth--; return j; }
            wrong(r, end == '}' ? "a , or } is missing" : "a , or ] is missing");
            goto bad;
        }
bad:
        json_free(j);
        return NULL;
    }
    static const char words[3][6] = {"null", "false", "true"};
    for (int i = 0; i < 3; i++) {
        size_t n = strlen(words[i]);
        if ((size_t)(r->end - r->s) >= n && !memcmp(r->s, words[i], n)) { r->s += n; return i ? json_new_bool(i - 1) : json_new_null(); }
    }
    return wrong(r, "this is not a value");
}

json_t* json_parse_data(const void* data, size_t size, const char** error) {
    reader r = {(const char*)data, (const char*)data, (const char*)data + size, NULL, 0};
    if (size >= 3 && !memcmp(data, "\xEF\xBB\xBF", 3)) r.s += 3;
    json_t* j = read_value(&r);
    if (j) space(&r);
    if (j && r.s < r.end) { json_free(j); j = NULL; wrong(&r, "there is more after the end"); }
    if (j) return j;
    if (!r.why) FAIL(NO_MEMORY);
    int64_t line = 1;
    char number[24];
    size_t n = 5;
    for (const char* s = r.start; s < r.s && s < r.end; s++) line += *s == '\n';
    memcpy(message, "Line ", 5);
    int_text(line, number);
    for (const char* s = number; *s; s++) message[n++] = *s;
    message[n++] = ':'; message[n++] = ' ';
    for (const char* s = r.why; *s && n < sizeof message - 2; s++) message[n++] = *s;
    message[n++] = '.';
    message[n] = 0;
    FAIL(message);
}
json_t* json_parse(const char* text, const char** error) { return json_parse_data(text, text ? strlen(text) : 0, error); }
json_t* json_load(const char* path, const char** error) {
    size_t size;
    uint8_t* data = os_load(path, 256u << 20, &size, error);
    if (!data) return NULL;
    json_t* j = json_parse_data(data, size, error);
    free(data);
    return j;
}

/* ------------------------------------------------------------------ write */

typedef struct { char* out; size_t len, cap; int bad; } text_t;
static void put(text_t* t, const char* s, size_t n) {
    if (t->bad) return;
    if (n + 1 > t->cap - t->len) {
        size_t cap = t->cap ? t->cap * 2 : 4096;
        while (cap - t->len < n + 1) cap *= 2;
        char* more = (char*)realloc(t->out, cap);
        if (!more) { t->bad = 1; return; }
        t->out = more;
        t->cap = cap;
    }
    memcpy(t->out + t->len, s, n);
    t->out[t->len += n] = 0;
}
static void put_string(text_t* t, const char* s) {
    put(t, "\"", 1);
    for (;;) {
        size_t n = 0;
        while (s[n] && (unsigned char)s[n] >= 32 && s[n] != '"' && s[n] != '\\') n++;
        put(t, s, n);
        s += n;
        if (!*s) break;
        char e[6] = {'\\', 0, '0', '0', 0, 0};
        int len = 2;
        switch (*s) {
        case '"': case '\\': e[1] = *s; break;
        case '\n': e[1] = 'n'; break;
        case '\r': e[1] = 'r'; break;
        case '\t': e[1] = 't'; break;
        default: e[1] = 'u'; e[4] = (char)('0' + (*s >> 4)); e[5] = "0123456789abcdef"[*s & 15]; len = 6;
        }
        put(t, e, (size_t)len);
        s++;
    }
    put(t, "\"", 1);
}
static void line(text_t* t, int pretty, int depth) {
    if (!pretty) return;
    put(t, "\n", 1);
    while (depth--) put(t, "    ", 4);
}
static void put_value(text_t* t, const json_t* j, int pretty, int depth) {
    char number[40];
    switch (j->type) {
    case JSON_BOOL: put(t, j->v.i ? "true" : "false", j->v.i ? 4 : 5); break;
    case JSON_NUMBER: put(t, number, (size_t)(j->whole ? int_text(j->v.i, number) : number_text(j->v.d, number))); break;
    case JSON_STRING: put_string(t, j->v.text); break;
    case JSON_ARRAY: case JSON_OBJECT:
        put(t, j->type == JSON_OBJECT ? "{" : "[", 1);
        for (int i = 0; i < j->count; i++) {
            if (i) put(t, ",", 1);
            line(t, pretty, depth + 1);
            if (j->keys) { put_string(t, j->keys[i]); put(t, ": ", pretty ? 2 : 1); }
            put_value(t, j->v.items[i], pretty, depth + 1);
        }
        if (j->count) line(t, pretty, depth);
        put(t, j->type == JSON_OBJECT ? "}" : "]", 1);
        break;
    default: put(t, "null", 4);
    }
}
char* json_write(const json_t* j, int pretty) {
    text_t t = {NULL, 0, 0, 0};
    if (!j) return NULL;
    put_value(&t, j, pretty, 0);
    if (pretty) put(&t, "\n", 1);
    if (t.bad) { free(t.out); return NULL; }
    return t.out;
}
void json_free_text(char* text) { free(text); }
int json_save(const json_t* j, const char* path, const char** error) {
    char* text = json_write(j, 1);
    if (!text) FAIL(NO_MEMORY);
    int ok = os_save(path, text, strlen(text), error);
    free(text);
    return ok;
}
