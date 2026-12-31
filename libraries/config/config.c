/* config.slib - see include/slib/config.h. */
#include "slib/config.h"
#include "../common/alloc.h"

#ifndef CONFIG_FOLDER
#define CONFIG_FOLDER "0:/settings"
#endif

typedef struct { char* key; char* value; } line_t;       /* key NULL: a comment or an empty line, as it was */
struct config { char path[400]; line_t* lines; int count, room; };

static int key_ok(const char* k) {
    if (!k || !*k || strlen(k) > 200) return 0;
    for (; *k; k++) if (!((*k >= 'a' && *k <= 'z') || (*k >= 'A' && *k <= 'Z') || (*k >= '0' && *k <= '9') || *k == '.' || *k == '_' || *k == '-')) return 0;
    return 1;
}
static int add(config_t* c, char* key, char* value) {
    if (value && c->count == c->room) {
        int room = c->room ? c->room * 2 : 32;
        line_t* more = (line_t*)pool_realloc(c->lines, (size_t)room * sizeof *more);
        if (more) { c->lines = more; c->room = room; }
    }
    if (!value || c->count == c->room) { pool_free(key); pool_free(value); return 0; }
    c->lines[c->count].key = key;
    c->lines[c->count++].value = value;
    return 1;
}
static int blank(char c) { return c == ' ' || c == '\t' || c == '\r'; }

static void read_line(config_t* c, const char* s, size_t n) {
    size_t a = 0, eq = 0, end;
    while (n && blank(s[n - 1])) n--;
    while (a < n && blank(s[a])) a++;
    while (eq < n && s[eq] != '=') eq++;
    end = eq;
    while (end > a && blank(s[end - 1])) end--;
    char* key = eq < n && end > a && s[a] != '#' && s[a] != ';' ? pool_text(s + a, end - a) : NULL;
    if (!key || !key_ok(key)) { pool_free(key); add(c, NULL, pool_text(s, n)); return; }
    for (a = eq + 1; a < n && blank(s[a]);) a++;
    if (n - a >= 2 && s[a] == '"' && s[n - 1] == '"') { a++; n--; }
    char* v = pool_text(s + a, n - a);
    if (v) {
        size_t o = 0;
        for (size_t i = 0; v[i]; i++) {
            if (v[i] == '\\' && (v[i + 1] == '\\' || v[i + 1] == 'n' || v[i + 1] == 'r')) { i++; v[o++] = v[i] == 'n' ? '\n' : v[i] == 'r' ? '\r' : '\\'; }
            else v[o++] = v[i];
        }
        v[o] = 0;
    }
    add(c, key, v);
}

config_t* config_open(const char* name) {
    config_t* c = (config_t*)calloc(1, sizeof *c);
    size_t n = name ? strlen(name) : 0, o = 0, size;
    int path = 0;
    if (!c) return NULL;
    for (size_t i = 0; i < n; i++) path |= name[i] == '/' || name[i] == ':';
    const char* parts[3] = {path ? "" : CONFIG_FOLDER "/", n ? name : "unnamed", path ? "" : ".conf"};
    for (int p = 0; p < 3; p++) for (const char* s = parts[p]; *s && o + 1 < sizeof c->path; s++) c->path[o++] = *s;
    uint8_t* data = os_load(c->path, 16u << 20, &size, NULL);
    for (size_t at = 0; data && at < size;) {
        size_t end = at;
        while (end < size && data[end] != '\n') end++;
        read_line(c, (const char*)data + at, end - at);
        at = end + 1;
    }
    free(data);
    return c;
}
void config_close(config_t* c) {
    if (!c) return;
    for (int i = 0; i < c->count; i++) { pool_free(c->lines[i].key); pool_free(c->lines[i].value); }
    pool_free(c->lines);
    free(c);
}

static line_t* find(const config_t* c, const char* key) {
    for (int i = c && key ? c->count : 0; i-- > 0;) if (c->lines[i].key && !strcmp(c->lines[i].key, key)) return &c->lines[i];
    return NULL;
}
const char* config_get(const config_t* c, const char* key, const char* otherwise) { line_t* l = find(c, key); return l ? l->value : otherwise; }
int64_t config_int(const config_t* c, const char* key, int64_t otherwise) {
    const char* s = config_get(c, key, "");
    int minus = *s == '-';
    uint64_t v = 0;
    s += minus;
    if (!*s) return otherwise;
    for (; *s; s++) {
        if (*s < '0' || *s > '9' || v > (uint64_t)INT64_MAX / 10) return otherwise;
        v = v * 10 + (uint64_t)(*s - '0');
    }
    if (v > (uint64_t)INT64_MAX) return otherwise;
    return minus ? -(int64_t)v : (int64_t)v;
}
int config_bool(const config_t* c, const char* key, int otherwise) {
    static const char words[8][6] = {"no", "yes", "false", "true", "off", "on", "0", "1"};
    const char* s = config_get(c, key, "");
    for (int i = 0; i < 8; i++) {
        size_t k = 0;
        while (s[k] && (s[k] >= 'A' && s[k] <= 'Z' ? s[k] + 32 : s[k]) == words[i][k]) k++;
        if (!s[k] && !words[i][k]) return i & 1;
    }
    return otherwise;
}

int config_set(config_t* c, const char* key, const char* value) {
    if (!c || !key_ok(key) || !value) return 0;
    char* v = pool_text(value, strlen(value));
    line_t* l = find(c, key);
    if (l && v) { pool_free(l->value); l->value = v; return 1; }
    if (l) return 0;
    char* k = pool_text(key, strlen(key));
    if (!k) { pool_free(v); return 0; }
    return add(c, k, v);
}
int config_set_int(config_t* c, const char* key, int64_t value) {
    char d[24];
    int n = 23;
    uint64_t u = value < 0 ? 0 - (uint64_t)value : (uint64_t)value;
    d[n] = 0;
    do d[--n] = (char)('0' + u % 10); while (u /= 10);
    if (value < 0) d[--n] = '-';
    return config_set(c, key, d + n);
}
int config_set_bool(config_t* c, const char* key, int on) { return config_set(c, key, on ? "yes" : "no"); }
void config_remove(config_t* c, const char* key) {
    for (line_t* l; (l = find(c, key));) {
        pool_free(l->key); pool_free(l->value);
        c->count--;
        for (int i = (int)(l - c->lines); i < c->count; i++) c->lines[i] = c->lines[i + 1];
    }
}

int config_save(config_t* c, const char** error) {
    size_t size = 1, n = 0;
    if (!c) FAIL(NO_MEMORY);
    for (int i = 0; i < c->count; i++) size += (c->lines[i].key ? strlen(c->lines[i].key) : 0) + 2 * strlen(c->lines[i].value) + 8;
    char* out = (char*)malloc(size);
    if (!out) FAIL(NO_MEMORY);
    for (int i = 0; i < c->count; i++) {
        const char* v = c->lines[i].value;
        size_t len = strlen(v);
        if (!c->lines[i].key) { memcpy(out + n, v, len); n += len; out[n++] = '\n'; continue; }
        size_t k = strlen(c->lines[i].key);
        memcpy(out + n, c->lines[i].key, k);
        n += k;
        memcpy(out + n, " = ", 3);
        n += 3;
        int quote = len && (blank(v[0]) || blank(v[len - 1]) || (v[0] == '"' && v[len - 1] == '"'));
        if (quote) out[n++] = '"';
        for (; *v; v++) {
            if (*v == '\\' || *v == '\n' || *v == '\r') { out[n++] = '\\'; out[n++] = *v == '\n' ? 'n' : *v == '\r' ? 'r' : '\\'; }
            else out[n++] = *v;
        }
        if (quote) out[n++] = '"';
        out[n++] = '\n';
    }
    if (!strncmp(c->path, CONFIG_FOLDER "/", sizeof CONFIG_FOLDER) && !os_is_folder(CONFIG_FOLDER)) os_make_folder(CONFIG_FOLDER);
    int ok = os_save(c->path, out, n, error);
    free(out);
    return ok;
}
