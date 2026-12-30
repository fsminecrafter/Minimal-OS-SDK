/* libFuzzer target: any bytes as a certificate chain plus a signature.
 * Input: records of 2 length bytes and data; the first is the signature. */
#include <stdlib.h>
#include <string.h>
#include <minimaSSL/tls13_verify.h>

extern const mssl_root_list test_roots;

int LLVMFuzzerTestOneInput(const uint8_t* d, size_t n) {
    static const uint16_t schemes[] = {0x0403, 0x0503, 0x0804, 0x0805, 0x0806, 0};
    static const uint8_t hash[32];
    static mssl_x509 x;
    mssl_cert c[8];
    size_t count = 0;
    while (n >= 2 && count < 8) {
        size_t l = (size_t)d[0] << 8 | d[1];
        d += 2; n -= 2;
        if (l > n) l = n;
        c[count].der = d; c[count++].len = l;
        d += l; n -= l;
    }
    if (count < 2) return 0;
    mssl_result r = mssl_x509_verify(&x, c + 1, count - 1, "good.test", 1800000000u, &test_roots);
    for (int i = 0; i < 6; i++) {
        mssl_result s = mssl_tls13_verify_signature(&x, schemes[i], hash, c[0].der, c[0].len);
        if (r != MSSL_OK && s == MSSL_OK) abort();
    }
    return 0;
}
