#include <string.h>
#include "bearssl/bearssl.h"
#include "minimaSSL/drbg.h"
#include "mssl_core.h"

void mssl_drbg_add(mssl_drbg* d, const void* data, size_t len) {
    br_sha256_context h;
    br_sha256_init(&h);
    br_sha256_update(&h, d->key, sizeof d->key);
    br_sha256_update(&h, data, len);
    br_sha256_out(&h, d->key);
    mssl_cleanse(&h, sizeof h);
}

void mssl_drbg_generate(mssl_drbg* d, void* out, size_t len) {
    /* The key is new for every request, so one fixed nonce is right. */
    static const uint8_t nonce[12];
    uint8_t key[32], block[64];
    uint8_t* p = out;
    memcpy(key, d->key, 32);
    memset(block, 0, sizeof block);
    br_chacha20_ct_run(key, nonce, 0, block, sizeof block);
    memcpy(d->key, block, 32);              /* block 0 is the next key */
    for (uint32_t counter = 1; len; ) {
        size_t n = len < sizeof block ? len : sizeof block;
        memset(block, 0, sizeof block);
        br_chacha20_ct_run(key, nonce, counter++, block, sizeof block);
        memcpy(p, block, n);
        p += n;
        len -= n;
    }
    mssl_cleanse(key, sizeof key);
    mssl_cleanse(block, sizeof block);
}
