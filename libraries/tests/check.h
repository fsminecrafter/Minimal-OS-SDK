#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
static int checks, failed;
#define CHECK(x) do { checks++; if (!(x)) { failed++; printf("FAILED %s:%d  %s\n", __FILE__, __LINE__, #x); } } while (0)
static int done(const char* name) { printf("%s: %d checks, %d failed\n", name, checks, failed); return failed != 0; }
static unsigned rnd_state = 1;
static unsigned rnd(unsigned n) { rnd_state = rnd_state * 1103515245u + 12345u; return (rnd_state >> 8) % n; }
/* Damages a copy of `data` in a few places, and sometimes cuts it off. */
__attribute__((unused)) static unsigned char* damage(const unsigned char* data, size_t n, size_t* size) {
    unsigned char* d = malloc(n + 1);
    memcpy(d, data, n);
    *size = rnd(4) || !n ? n : rnd((unsigned)n);
    for (unsigned k = 1 + rnd(8); k-- && n;) d[rnd(rnd(2) ? (unsigned)n : n < 200 ? (unsigned)n : 200)] = rnd(3) ? (unsigned char)rnd(256) : (unsigned char)(rnd(2) ? 255 : 0);
    unsigned char* exact = malloc(*size ? *size : 1);      /* so that reading past its end is noticed */
    memcpy(exact, d, *size);
    free(d);
    return exact;
}
