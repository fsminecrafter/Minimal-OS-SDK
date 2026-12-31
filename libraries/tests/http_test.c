/* http.slib against a server made of canned answers, cut into pieces. */
#include <stdint.h>
#include <stddef.h>
struct address_; static int net_up(void);
static long clock_ms; static long net_now(void) { return clock_ms; } static void net_wait(long ms) { clock_ms += ms; }
#define NET_TEST
typedef struct { int dummy; } net_test_t;
static long net_recv(int tls, long c, void* data, uint32_t n);
static int net_send(int tls, long c, const void* data, size_t n);
static void net_close(int tls, long c);
#define net_open(a, timeout, why) test_open((a)->tls, (a)->host, (a)->port, why)
static long test_open(int tls, const char* host, int port, const char** why);
#include "../http/http.c"
#include "check.h"

static int up = 1, opened, closed_;
static char sent[70000], hosts[4000];
static size_t sent_n;
static const char* answers[12];
static size_t sizes[12], at;
static int turn, last_state;            /* what comes after the data: -1 closed, 0 silence, -2 broken */
static unsigned most;
static int net_up(void) { return up; }
static long test_open(int tls, const char* host, int port, const char** why) {
    if (!strcmp(host, "nowhere")) { *why = NO_HOST; return 0; }
    sprintf(hosts + strlen(hosts), "%d %s %d;", tls, host, port);
    opened++; at = 0; sent_n = 0;
    return ++turn;
}
static int net_send(int tls, long c, const void* d, size_t n) { (void)tls; (void)c; memcpy(sent + sent_n, d, n); sent[sent_n += n] = 0; return 1; }
static long net_recv(int tls, long c, void* d, uint32_t n) {
    (void)tls;
    if (!answers[c - 1]) return -1;
    size_t size = sizes[c - 1] ? sizes[c - 1] : strlen(answers[c - 1]);
    if (at == size) return last_state;
    if (most && rnd(4) == 0) return 0;
    size_t part = size - at < n ? size - at : n;
    if (most && part > most) part = 1 + rnd(most);
    memcpy(d, answers[c - 1] + at, part);
    at += part;
    return (long)part;
}
static void net_close(int tls, long c) { (void)tls; (void)c; closed_++; }
static void reset(const char* a, const char* b) { memset(answers, 0, sizeof answers); memset(sizes, 0, sizeof sizes); answers[0] = a; answers[1] = b; turn = 0; hosts[0] = 0; last_state = -1; }
static int stop(void* d, uint64_t done, uint64_t total) { (void)total; *(uint64_t*)d = done; return done < 3; }

int main(int c, char** v) {
    const char* e = NULL;
    http_response_t* r;
    for (int pass = 0; pass < 40; pass++) {
        most = pass ? 1 + (unsigned)pass % 9 : 0;
        reset("HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nX-Two:  a b \r\nContent-Length: 5\r\n\r\nhelloXX", NULL);
        r = http_get("https://site.org/a b?q=\xC3\xA5#part", &e);
        CHECK(r && r->status == 200 && r->size == 5 && !strcmp(r->body, "hello") && !strcmp(r->type, "text/plain") && !strcmp(hosts, "1 site.org 443;"));
        CHECK(!strncmp(sent, "GET /a%20b?q=%C3%A5 HTTP/1.1\r\nHost: site.org\r\n", 46));
        char h[10]; CHECK(http_header(r, "x-two", h, sizeof h) && !strcmp(h, "a b") && http_header(r, "CONTENT-type", h, 5) && !strcmp(h, "text") && !http_header(r, "x", h, 5) && !h[0]);
        http_free(r);
        reset("HTTP/1.1 100 Continue\r\n\r\nHTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n4\r\nWiki\r\nA;x=y\r\npedia in\r\n\r\n0\r\nT: 1\r\n\r\n", NULL);
        r = http_get("http://h:8080", &e); CHECK(r && !strcmp(r->body, "Wikipedia in\r\n") && !strcmp(hosts, "0 h 8080;") && strstr(sent, "GET / HTTP/1.1\r\nHost: h:8080\r\n")); http_free(r);
        reset("HTTP/1.0 404 Not Found\r\n\r\nno end", NULL); r = http_get("http://h/", &e); CHECK(r && r->status == 404 && !strcmp(r->body, "no end")); http_free(r);
        reset("HTTP/1.1 200 OK\r\nContent-Length: 9\r\n\r\nshort", NULL); r = http_get("http://h/", &e); CHECK(!r && !strcmp(e, BROKEN));
        reset("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n4\r\nWi", NULL); r = http_get("http://h/", &e); CHECK(!r && !strcmp(e, BROKEN));
        reset("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\nzz\r\nWi", NULL); r = http_get("http://h/", &e); CHECK(!r && !strcmp(e, NONSENSE));
        reset("hello, this is not http at all\r\n\r\n", NULL); r = http_get("http://h/", &e); CHECK(!r && !strcmp(e, NONSENSE));
        reset("HTTP/1.1 200 OK\r\nContent-Length: 9\r\n\r\nshort", NULL); last_state = 0; r = http_get("http://h/", &e); CHECK(!r && !strcmp(e, TIMED_OUT));
        /* Redirects. */
        reset("HTTP/1.1 302 Found\r\nLocation: ../x/y?z\r\nContent-Length: 0\r\n\r\n", "HTTP/1.1 204 None\r\n\r\n");
        r = http_post("https://a.b/dir/f?1", "text/x", "data", 4, &e); CHECK(r && r->status == 204 && !r->size && !strcmp(r->url, "https://a.b/dir/../x/y?z") && !strncmp(sent, "GET ", 4) && !strstr(sent, "data")); http_free(r);
        reset("HTTP/1.1 307 T\r\nLocation: //c.d:99/q\r\n\r\n", "HTTP/1.1 200 OK\r\n\r\n");
        http_request_t q = {.url = "https://a.b", .headers = "Authorization: secret\r\nX-Mine: 1\r\n", .body = "data", .body_size = 4};
        r = http_send(&q, &e); CHECK(r && !strcmp(hosts, "1 a.b 443;1 c.d 99;") && !strncmp(sent, "POST /q ", 8) && !strstr(sent, "secret") && strstr(sent, "X-Mine: 1\r\n") && strstr(sent, "Content-Length: 4\r\n") && !strcmp(sent + sent_n - 8, "\r\n\r\ndata")); http_free(r);
        reset("HTTP/1.1 301 M\r\nLocation: http://a.b/\r\n\r\n", "HTTP/1.1 200 OK\r\n\r\n"); CHECK(!http_get("https://a.b/", &e) && strstr(e, "not secure"));
        reset("HTTP/1.1 301 M\r\nLocation: ftp://a.b/\r\n\r\n", NULL); r = http_get("http://a.b/", &e); http_free(r); CHECK(!r);
        for (int i = 0; i < 12; i++) answers[i] = "HTTP/1.1 301 M\r\nLocation: /\r\n\r\n";
        turn = 0; CHECK(!http_get("http://a.b/", &e) && strstr(e, "only leads"));
        /* gzip */
        static unsigned char z[4000]; memcpy(z, "HTTP/1.1 200 OK\r\nContent-Encoding: gzip\r\n\r\n", 43);
        FILE* p = popen("printf 'abc%.0s' $(seq 1000) | gzip -c", "r"); size_t n = 43 + fread(z + 43, 1, sizeof z - 43, p); pclose(p);
        reset((char*)z, NULL); sizes[0] = n; r = http_get("http://h/", &e); CHECK(r && r->size == 3000 && !memcmp(r->body + 2997, "abc", 4)); http_free(r);
        /* To a file. */
        remove("f.bin");
        reset("HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nhello", NULL); CHECK(http_download("http://h/f", "f.bin", NULL, NULL, &e) && !system("[ \"$(cat f.bin)\" = hello ] && [ ! -e f.bin.part ]"));
        reset("HTTP/1.1 200 OK\r\nContent-Length: 6\r\n\r\nhello", NULL); CHECK(!http_download("http://h/f", "f.bin", NULL, NULL, &e) && !strcmp(e, BROKEN) && !system("[ \"$(cat f.bin)\" = hello ] && [ ! -e f.bin.part ]"));
        reset("HTTP/1.1 404 No\r\nContent-Length: 5\r\n\r\nhello", NULL); CHECK(!http_download("http://h/f", "g.bin", NULL, NULL, &e) && strstr(e, "doesn't have") && access("g.bin", F_OK));
        uint64_t d = 0; reset("HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nhello", NULL); CHECK(!http_download("http://h/f", "g.bin", stop, &d, &e) && !strcmp(e, STOPPED) && d >= 3 && access("g.bin.part", F_OK));
        q = (http_request_t){.url = "http://h/", .max_size = 4}; reset("HTTP/1.1 200 OK\r\n\r\nhello", NULL); CHECK(!http_send(&q, &e) && !strcmp(e, LARGE));
        q = (http_request_t){.url = "http://h/", .method = "HEAD"}; reset("HTTP/1.1 200 OK\r\nContent-Length: 500\r\n\r\n", NULL); last_state = 0; r = http_send(&q, &e); CHECK(r && r->status == 200 && !r->size); http_free(r);
    }
    CHECK(opened == closed_);
    CHECK(!http_get("ftp://x", &e) && !http_get("http://", &e) && !http_get("http://a:0/", &e) && !http_get("http://a:99999/", &e) && !http_get("http://u@h/", &e) && !http_get(NULL, &e) && !strcmp(e, BAD_URL));
    CHECK(!http_get("http://nowhere/", &e) && !strcmp(e, NO_HOST)); up = 0; CHECK(!http_get("http://h/", &e) && !strcmp(e, NO_NETWORK)); up = 1;
    char x[8]; CHECK(http_escape("a b", x, 8) && !strcmp(x, "a%20b") && !http_escape("a b c", x, 8) && !x[0]);
    if (c > 1) {
        static const char* const seeds[] = {"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\nX: 1\r\n\r\n4\r\nWiki\r\nA;x=y\r\npedia in\r\n\r\n0\r\nT: 1\r\n\r\n", "HTTP/1.1 200 OK\r\nContent-Length: 5\r\nContent-Encoding: gzip\r\n\r\nhello there, all of you", "HTTP/1.1 302 Found\r\nLocation: ../x/y?z\r\nContent-Length: 0\r\n\r\n"};
        time_t end = time(NULL) + 6; unsigned long rounds = 0;
        for (rnd_state = (unsigned)end; time(NULL) < end; rounds++) {
            size_t m; const char* s = seeds[rounds % 3]; unsigned char* d = damage((const unsigned char*)s, strlen(s), &m);
            if (!m) { free(d); continue; }
            reset((char*)d, (char*)d); sizes[0] = sizes[1] = m; most = rnd(20);
            http_free(http_get("http://h/dir/", &e)); free(d);
        }
        printf("http: %lu damaged answers\n", rounds);
    }
    (void)v;
    return done("http");
}
