/* x509_check HOST UNIX_TIME [-v SCHEME HASHFILE SIGFILE] CERT.der...
 * Prints the result as text. Trusts the roots in `test_roots`, or Mozilla's
 * with HOST prefixed by "moz:". Used by tests/x509.sh. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <minimaSSL/tls13_verify.h>

extern const mssl_root_list test_roots;

static uint8_t* load(const char* path, size_t* n) {
    FILE* f = fopen(path, "rb");
    if (!f) { perror(path); exit(2); }
    uint8_t* b = malloc(70000);
    *n = fread(b, 1, 70000, f);
    fclose(f);
    return b;
}

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    const char *host = argv[1], *scheme = NULL, *hash = NULL, *sig = NULL;
    const mssl_root_list* roots = &test_roots;
    if (!strncmp(host, "moz:", 4)) { host += 4; roots = &mssl_mozilla_roots; }
    int i = 3;
    if (argc > 6 && !strcmp(argv[3], "-v")) { scheme = argv[4]; hash = argv[5]; sig = argv[6]; i = 7; }
    mssl_cert chain[16];
    size_t n = 0, hn, sn;
    for (; i < argc && n < 16; i++, n++) chain[n].der = load(argv[i], &chain[n].len);
    mssl_x509* x = malloc(sizeof *x);
    mssl_result r = mssl_x509_verify(x, chain, n, host, strtoull(argv[2], NULL, 10), roots);
    if (r == MSSL_OK && scheme) {
        uint8_t *h = load(hash, &hn), *s = load(sig, &sn);
        r = mssl_tls13_verify_signature(x, (uint16_t)strtoul(scheme, NULL, 16), h, s, sn);
        free(h); free(s);
    }
    puts(mssl_strerror(r));
    while (n--) free((void*)chain[n].der);
    free(x);
    return 0;
}
