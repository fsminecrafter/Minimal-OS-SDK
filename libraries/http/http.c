/* http.slib - see include/slib/http.h. */
#include "slib/http.h"
#include "../common/deflate.h"

#ifndef SLIB_HOST
#include "net.h"
#define net_up() mos_net_is_up()
#define net_now() mos_uptime()
#define net_wait(ms) mos_sleep(ms)
#endif

#define URL_MAX 2048
#define HEAD_MAX 65536
#define IDLE_MS 15000

static const char NO_NETWORK[] = "This computer is not connected to a network.";
static const char BAD_URL[] = "This is not a web address. They start with http:// or https://.";
static const char NO_HOST[] = "The server was not found.";
static const char NO_ANSWER[] = "The server could not be reached.";
static const char BROKEN[] = "The connection ended too early.";
static const char TIMED_OUT[] = "The server took too long.";
static const char NONSENSE[] = "The server sent something that is not a web answer.";
static const char LARGE[] = "The answer is too large.";
static const char STOPPED[] = "Stopped.";

static int same_word(const char* a, const char* b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        char x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z') x = (char)(x + 32);
        if (y >= 'A' && y <= 'Z') y = (char)(y + 32);
        if (x != y) return 0;
    }
    return 1;
}

/* ---------------------------------------------------------------- address */

typedef struct { int tls; uint16_t port; char host[256]; const char* path; } address;

static int read_url(const char* url, address* a) {
    size_t n = 0;
    uint32_t port = 0;
    if (!strncmp(url, "http://", 7)) { a->tls = 0; url += 7; }
    else if (!strncmp(url, "https://", 8)) { a->tls = 1; url += 8; }
    else return 0;
    while (url[n] && url[n] != '/' && url[n] != '?' && url[n] != '#' && url[n] != ':') {
        if (n + 1 >= sizeof a->host || url[n] == '@' || (unsigned char)url[n] <= 32) return 0;
        a->host[n] = url[n];
        n++;
    }
    a->host[n] = 0;
    if (!n) return 0;
    if (url[n] == ':') {
        while (url[++n] >= '0' && url[n] <= '9') if ((port = port * 10 + (uint32_t)(url[n] - '0')) > 65535) return 0;
        if (!port || (url[n] && url[n] != '/' && url[n] != '?' && url[n] != '#')) return 0;
    }
    a->port = (uint16_t)(port ? port : a->tls ? 443 : 80);
    a->path = url + n;
    return 1;
}

/* An address in the answer of `base`, in full. */
static int join_url(const char* base, const char* to, size_t to_size, char* out) {
    size_t keep, o;
    address a;
    if (!to_size || !read_url(base, &a)) return 0;
    if ((to_size > 7 && same_word(to, "http://", 7)) || (to_size > 8 && same_word(to, "https://", 8))) keep = 0;
    else if (to_size > 1 && to[0] == '/' && to[1] == '/') keep = a.tls ? 6 : 5;
    else {
        size_t end = 0, slash = 0;
        while (a.path[end] && a.path[end] != '?' && a.path[end] != '#') { if (a.path[end] == '/') slash = end + 1; end++; }
        keep = (size_t)(a.path - base) + (to[0] == '/' ? 0 : to[0] == '?' ? end : slash);
    }
    o = keep;
    if (keep + to_size + 2 > URL_MAX) return 0;
    memmove(out, base, keep);
    if (keep == (size_t)(a.path - base) && to[0] != '/' && keep) out[o++] = '/';
    memcpy(out + o, to, to_size);
    out[o + to_size] = 0;
    return 1;
}

int http_escape(const char* text, char* out, size_t size) {
    size_t n = 0;
    for (; *text; text++) {
        unsigned char c = (unsigned char)*text;
        int plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~';
        if (n + (plain ? 1 : 3) >= size) { if (size) out[0] = 0; return 0; }
        if (plain) { out[n++] = (char)c; continue; }
        out[n++] = '%';
        out[n++] = "0123456789ABCDEF"[c >> 4];
        out[n++] = "0123456789ABCDEF"[c & 15];
    }
    if (!size) return 0;
    out[n] = 0;
    return 1;
}

/* ------------------------------------------------------------- connection */

#ifndef SLIB_HOST
/* The network stack says "busy" for a moment now and then. */
static int busy(long r) { return r == (long)SYS_ERR_BUSY; }

static long net_open(const address* a, uint32_t timeout, const char** why) {
    long start = net_now();
    uint32_t ip = mos_ip_parse(a->host);
    while (!ip) {
        long left = (long)timeout - (net_now() - start);
        *why = NO_HOST;
        if (left <= 0) return 0;
        long r = mos_net_resolve(a->host, &ip, left > 5000 ? 5000u : (uint32_t)left);
        if (r == (long)SYS_SUCCESS) break;
        if (!busy(r)) return 0;
        net_wait(10);
    }
    for (;;) {
        long left = (long)timeout - (net_now() - start);
        int cert = 0;
        *why = NO_ANSWER;
        if (left <= 0) return 0;
        long c = a->tls ? mos_tls13_open(ip, a->port, a->host, (uint32_t)left, false, &cert) : mos_tcp_connect(ip, a->port, (uint32_t)left);
        if (c == (long)SYS_ERR_CERT) *why = mos_tls13_cert_error_text(cert);
        else if (a->tls) *why = "No secure connection could be made. The server may be out of reach or lack TLS 1.3.";
        if (!busy(c)) return c > 0 ? c : 0;
        net_wait(10);
    }
}
static int net_send(int tls, long c, const void* data, size_t n) {
    long start = net_now();
    while (n) {
        uint32_t part = n > 4096 ? 4096 : (uint32_t)n;
        long r = tls ? mos_tls13_send(c, data, part) : mos_tcp_send(c, data, part);
        if (busy(r) && net_now() - start < IDLE_MS) { net_wait(5); continue; }
        if (r <= 0 || r > (long)part) return 0;
        data = (const uint8_t*)data + r;
        n -= (size_t)r;
        start = net_now();
    }
    return 1;
}
/* Bytes; 0: nothing yet; -1: closed; -2: broken. */
static long net_recv(int tls, long c, void* data, uint32_t n) {
    long r = tls ? mos_tls13_recv(c, data, n, 200) : mos_tcp_recv(c, data, n);
    return busy(r) ? 0 : r == (long)SYS_ERR_NOTFOUND ? -1 : r < 0 ? -2 : r;
}
static void net_close(int tls, long c) {
    for (int i = 0; i < 100 && busy(tls ? mos_tls13_close(c) : mos_tcp_close(c)); i++) net_wait(10);
}
#endif

/* ---------------------------------------------------------------- request */

typedef struct { char* out; size_t len, cap; int bad; } text;
static void add(text* t, const char* s, size_t n) {
    if (t->bad || !n) return;
    if (n >= t->cap - t->len) {
        size_t cap = t->cap ? t->cap * 2 : 4096;
        while (cap - t->len <= n) cap *= 2;
        char* more = (char*)realloc(t->out, cap);
        if (!more) { t->bad = 1; return; }
        t->out = more;
        t->cap = cap;
    }
    memcpy(t->out + t->len, s, n);
    t->len += n;
    t->out[t->len] = 0;
}
static void adds(text* t, const char* s) { add(t, s, strlen(s)); }
static void add_number(text* t, uint64_t v) { char d[24]; int n = 24; do d[--n] = (char)('0' + v % 10); while (v /= 10); add(t, d + n, (size_t)(24 - n)); }

/* One header out of many; its value's start, or NULL. */
static const char* header_of(const char* all, const char* name, size_t* size) {
    size_t n = strlen(name);
    for (const char* s = all; s && *s;) {
        const char* end = s;
        while (*end && *end != '\n') end++;
        if ((size_t)(end - s) > n && s[n] == ':' && same_word(s, name, n)) {
            s += n + 1;
            while (s < end && (*s == ' ' || *s == '\t')) s++;
            while (end > s && (end[-1] == '\r' || end[-1] == ' ' || end[-1] == '\t')) end--;
            *size = (size_t)(end - s);
            return s;
        }
        s = *end ? end + 1 : end;
    }
    return NULL;
}
int http_header(const http_response_t* r, const char* name, char* out, size_t out_size) {
    size_t n = 0;
    const char* v = r ? header_of(r->headers, name, &n) : NULL;
    if (!out_size) return v != NULL;
    if (n >= out_size) n = out_size - 1;
    if (v) memcpy(out, v, n);
    out[v ? n : 0] = 0;
    return v != NULL;
}
static int has_word(const char* s, size_t n, const char* word) {
    size_t m = strlen(word);
    for (size_t i = 0; s && i + m <= n; i++) if (same_word(s + i, word, m)) return 1;
    return 0;
}

/* Where the answer's body goes: to memory or to a file. */
typedef struct {
    text body;
    os_file file;
    char part[512];
    int to_file;
    uint64_t done, total, most;
    const http_request_t* q;
    const char* why;
} sink;

static int take(sink* k, const char* data, size_t n) {
    if (n > k->most - k->done) { k->why = LARGE; return 0; }
    if (k->to_file) { if (n && !os_write(&k->file, data, n)) { k->why = NOT_WRITTEN; return 0; } }
    else add(&k->body, data, n);
    if (k->body.bad) { k->why = NO_MEMORY; return 0; }
    k->done += n;
    if (k->q->progress && !k->q->progress(k->q->progress_data, k->done, k->total)) { k->why = STOPPED; return 0; }
    return 1;
}

/* Transfer-Encoding: chunked, however it is cut up. */
typedef struct { int state; uint64_t left; int digits; } chunks;    /* 0 size, 1 rest of its line, 2 data, 3 CR LF after it, 4 trailer, 5 end */
static int take_chunks(chunks* c, sink* k, const char* s, size_t n) {
    while (n && c->state != 5) {
        char x = *s;
        if (c->state == 2) {
            size_t part = c->left < n ? (size_t)c->left : n;
            if (!take(k, s, part)) return 0;
            s += part; n -= part;
            if (!(c->left -= part)) c->state = 3;
            continue;
        }
        s++; n--;
        if (c->state == 0) {
            unsigned d = x >= '0' && x <= '9' ? (unsigned)(x - '0') : (x | 32) >= 'a' && (x | 32) <= 'f' ? (unsigned)((x | 32) - 'a' + 10) : 99;
            if (d < 16 && c->digits < 15) { c->left = c->left << 4 | d; c->digits++; continue; }
            if (!c->digits || d < 16) { k->why = NONSENSE; return 0; }
            c->state = 1;
        }
        if (c->state == 1) { if (x == '\n') { c->state = c->left ? 2 : 4; c->digits = 0; } }
        else if (c->state == 3) { if (x == '\n') { c->state = 0; c->left = 0; c->digits = 0; } else if (x != '\r') { k->why = NONSENSE; return 0; } }
        else if (c->state == 4) { if (x == '\n') { if (!c->digits) c->state = 5; c->digits = 0; } else if (x != '\r') c->digits = 1; }
    }
    return 1;
}

/* One request without following redirects. */
static http_response_t* once(const http_request_t* q, const char* method, const char* url, int with_body, int foreign, const char** why) {
    const uint32_t timeout = q->timeout_ms ? q->timeout_ms : IDLE_MS;
    address a;
    text t = {NULL, 0, 0, 0}, head = {NULL, 0, 0, 0};
    http_response_t* r = NULL;
    chunks c = {0, 0, 0};
    sink k;
    long conn = 0, last;
    size_t n, size;
    const char* v;
    int closed = 0, sized = 0, chunked = 0, zipped = 0, no_body = 0;
    char* buffer = NULL;
    memset(&k, 0, sizeof k);
    k.q = q;

    *why = BAD_URL;
    if (!read_url(url, &a)) return NULL;
    *why = NO_NETWORK;
    if (!net_up()) return NULL;
    adds(&t, method);
    adds(&t, a.path[0] == '/' ? " " : " /");
    for (const char* s = a.path; *s && *s != '#'; s++) {
        unsigned char x = (unsigned char)*s;
        if (x > 32 && x < 127) add(&t, s, 1);
        else { char e[3] = {'%', "0123456789ABCDEF"[x >> 4], "0123456789ABCDEF"[x & 15]}; add(&t, e, 3); }
    }
    adds(&t, " HTTP/1.1\r\nHost: ");
    adds(&t, a.host);
    if (a.port != (a.tls ? 443 : 80)) { adds(&t, ":"); add_number(&t, a.port); }
    adds(&t, "\r\nConnection: close\r\n");
    if (!q->headers || !header_of(q->headers, "User-Agent", &n)) adds(&t, "User-Agent: Minimal-OS\r\n");
    if (!q->headers || !header_of(q->headers, "Accept", &n)) adds(&t, "Accept: */*\r\n");
    if (!q->save_to) adds(&t, "Accept-Encoding: gzip\r\n");
    if (with_body) { adds(&t, "Content-Length: "); add_number(&t, q->body_size); adds(&t, "\r\n"); }
    for (const char* s = q->headers; s && *s;) {            /* secrets stay with the server they are for */
        const char* end = s;
        while (*end && *end != '\n') end++;
        if (end > s + 1 && !(foreign && (same_word(s, "authorization:", 14) || same_word(s, "cookie:", 7)))) {
            add(&t, s, (size_t)(end - s) - (end[-1] == '\r'));
            adds(&t, "\r\n");
        }
        s = *end ? end + 1 : end;
    }
    adds(&t, "\r\n");
    *why = NO_MEMORY;
    if (t.bad || !(buffer = (char*)malloc(16384))) goto out;
    if (!(conn = net_open(&a, timeout, why))) goto out;
    *why = BROKEN;
    if (!net_send(a.tls, conn, t.out, t.len) || (with_body && !net_send(a.tls, conn, q->body, q->body_size))) goto out;

    last = net_now();
    while (!closed) {
        long got = net_recv(a.tls, conn, buffer, 16384);
        if (got == -2) { *why = BROKEN; goto out; }
        if (got == -1) { closed = 1; break; }
        if (!got) {
            if (net_now() - last > (long)timeout) { *why = TIMED_OUT; goto out; }
            if (q->progress && r && !q->progress(q->progress_data, k.done, k.total)) { *why = STOPPED; goto out; }
            net_wait(5);
            continue;
        }
        last = net_now();
        const char* data = buffer;
        n = (size_t)got;
        while (!r) {
            /* The headers, up to an empty line. */
            size_t from = head.len > 3 ? head.len - 3 : 0, end = 0;
            add(&head, data, n);
            if (head.bad) { *why = NO_MEMORY; goto out; }
            for (size_t i = from; i + 3 < head.len && !end; i++) if (!memcmp(head.out + i, "\r\n\r\n", 4)) end = i + 4;
            *why = NONSENSE;
            if (!end && head.len > HEAD_MAX) goto out;
            if (!end) { n = 0; break; }
            data += n - (head.len - end);
            n = head.len - end;
            head.out[end - 2] = 0;
            if (end < 16 || memcmp(head.out, "HTTP/1.", 7) || head.out[8] != ' ') goto out;
            int status = 0;
            for (int i = 9; i < 12; i++) { if (head.out[i] < '0' || head.out[i] > '9') goto out; status = status * 10 + head.out[i] - '0'; }
            if (status < 100) goto out;
            if (status < 200) { head.len = 0; if (!n) break; continue; }     /* "wait for it" */
            *why = NO_MEMORY;
            if (!(r = (http_response_t*)calloc(1, sizeof *r))) goto out;
            char* lines = head.out;
            while (*lines && *lines != '\n') lines++;
            r->status = status;
            r->headers = head.out;
            head.out = NULL;
            size = (size_t)(lines + (*lines == '\n') - r->headers);
            memmove(r->headers, r->headers + size, strlen(r->headers) - size + 1);
            memcpy(r->url, url, strlen(url) + 1);
            http_header(r, "content-type", r->type, sizeof r->type);
            no_body = same_word(method, "HEAD", 5) || status == 204 || status == 304 || (status >= 300 && status < 400 && header_of(r->headers, "location", &size));
            v = header_of(r->headers, "transfer-encoding", &size);
            chunked = has_word(v, size, "chunked");
            v = header_of(r->headers, "content-encoding", &size);
            zipped = v && !q->save_to && has_word(v, size, "gzip");
            v = header_of(r->headers, "content-length", &size);
            if (v && !chunked) {
                *why = NONSENSE;
                if (!size || size > 18) goto out;
                for (size_t i = 0; i < size; i++) { if (v[i] < '0' || v[i] > '9') goto out; k.total = k.total * 10 + (uint64_t)(v[i] - '0'); }
                sized = 1;
            }
            k.to_file = q->save_to && status == 200 && !no_body;
            k.most = q->max_size ? q->max_size : k.to_file ? ~0ull : 64u << 20;
            *why = LARGE;
            if (!no_body && k.total > k.most) goto out;
            if (k.to_file) {
                size_t len = strlen(q->save_to);
                *why = NOT_WRITTEN;
                if (!len || len + 6 > sizeof k.part || os_is_folder(q->save_to)) { k.to_file = 0; goto out; }
                memcpy(k.part, q->save_to, len);
                memcpy(k.part + len, ".part", 6);
                if (!os_create(&k.file, k.part)) { k.to_file = 0; goto out; }
            }
        }
        if (!r) continue;
        if (no_body) break;
        if (sized && n > k.total - k.done) n = (size_t)(k.total - k.done);
        if (n && !(chunked ? take_chunks(&c, &k, data, n) : take(&k, data, n))) { *why = k.why; goto out; }
        if (chunked ? c.state == 5 : sized && k.done == k.total) break;
    }
    *why = BROKEN;
    if (!r || (!no_body && (chunked ? c.state != 5 : sized && k.done != k.total))) goto out;
    if (k.to_file) {
        int ok = os_close(&k.file);
        k.to_file = 0;
        if (!ok || !os_rename(k.part, q->save_to)) { os_delete(k.part); *why = NOT_WRITTEN; goto out; }
        r->size = 0;
    } else if (zipped && k.body.len) {
        /* gzip: a head of 10 bytes and perhaps a name; then the data. */
        const uint8_t* d = (const uint8_t*)k.body.out;
        size_t at = 10;
        df_in s;
        memset(&s, 0, sizeof s);
        *why = NONSENSE;
        if (k.body.len < 18 || d[0] != 31 || d[1] != 139 || d[2] != 8 || (d[3] & 0xE6)) goto out;
        for (int i = 0; i < ((d[3] >> 3 & 1) + (d[3] >> 4 & 1)); i++) { while (at < k.body.len && d[at]) at++; at++; }
        if (at >= k.body.len) goto out;
        s.in = d; s.size = k.body.len; s.pos = at; s.max = (size_t)k.most;
        if (!df_unpack(&s)) { *why = s.bad == 2 ? LARGE : s.bad == 3 ? NO_MEMORY : NONSENSE; free(s.out); goto out; }
        free(k.body.out);
        k.body.out = (char*)s.out;
        k.body.len = s.len;
    }
    if (!k.body.out && !(k.body.out = (char*)malloc(1))) { *why = NO_MEMORY; goto out; }
    k.body.out[k.body.len] = 0;
    r->body = k.body.out;
    r->size = k.body.len;
    k.body.out = NULL;
    *why = NULL;
out:
    if (conn) net_close(a.tls, conn);
    if (k.to_file) { os_close(&k.file); os_delete(k.part); }
    if (*why && r) { http_free(r); r = NULL; }
    free(k.body.out);
    free(head.out);
    free(t.out);
    free(buffer);
    return r;
}

http_response_t* http_send(const http_request_t* q, const char** error) {
    char url[URL_MAX];
    const char* why = BAD_URL;
    if (!q || !q->url || strlen(q->url) >= URL_MAX) FAIL(BAD_URL);
    memcpy(url, q->url, strlen(q->url) + 1);
    int with_body = q->body != NULL, foreign = 0;
    const char* method = q->method ? q->method : with_body ? "POST" : "GET";
    for (int turns = 0; turns < 10; turns++) {
        size_t n;
        address from, to;
        http_response_t* r = once(q, method, url, with_body, foreign, &why);
        if (!r) FAIL(why);
        const char* next = r->status >= 301 && r->status <= 308 && r->status != 304 && r->status != 305 && r->status != 306 ? header_of(r->headers, "location", &n) : NULL;
        if (!next) return r;
        if (r->status == 303 || (r->status < 303 && !strcmp(method, "POST"))) { if (strcmp(method, "HEAD")) method = "GET"; with_body = 0; }
        int ok = read_url(q->url, &from) && join_url(url, next, n, url) && read_url(url, &to);
        http_free(r);
        if (!ok) FAIL("The server points to an address that can't be opened.");
        if (from.tls && !to.tls) FAIL("The secure address leads to one that is not secure.");
        foreign = strcmp(from.host, to.host) != 0 || from.port != to.port;
    }
    FAIL("The address only leads to other addresses.");
}
http_response_t* http_get(const char* url, const char** error) {
    http_request_t q;
    memset(&q, 0, sizeof q);
    q.url = url;
    return http_send(&q, error);
}
http_response_t* http_post(const char* url, const char* type, const void* data, size_t size, const char** error) {
    char header[160] = "Content-Type: ";
    size_t n = type ? strlen(type) : 0;
    http_request_t q;
    memset(&q, 0, sizeof q);
    if (n > 128) FAIL("The type of the data is too long.");
    if (n) { memcpy(header + 14, type, n); memcpy(header + 14 + n, "\r\n", 3); q.headers = header; }
    q.url = url;
    q.body = data ? data : "";
    q.body_size = data ? size : 0;
    return http_send(&q, error);
}
int http_download(const char* url, const char* path, http_progress_t progress, void* data, const char** error) {
    http_request_t q;
    memset(&q, 0, sizeof q);
    q.url = url;
    q.save_to = path;
    q.progress = progress;
    q.progress_data = data;
    if (!path) FAIL(NOT_WRITTEN);
    http_response_t* r = http_send(&q, error);
    if (!r) return 0;
    int status = r->status;
    http_free(r);
    if (status == 404 || status == 410) FAIL("The server doesn't have this file.");
    if (status == 401 || status == 403) FAIL("The server doesn't give this file to everyone.");
    if (status != 200) FAIL("The server could not send the file.");
    return 1;
}
void http_free(http_response_t* r) {
    if (!r) return;
    free(r->body);
    free(r->headers);
    free(r);
}
