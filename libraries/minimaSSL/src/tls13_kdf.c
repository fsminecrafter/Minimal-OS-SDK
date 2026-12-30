#include <string.h>
#include "bearssl/bearssl.h"
#include "minimaSSL/tls13_kdf.h"

void mssl_hmac_sha256(const void* key, size_t key_len, const void* msg, size_t msg_len,
                      uint8_t out[32]) {
    br_hmac_key_context k;
    br_hmac_context h;
    br_hmac_key_init(&k, &br_sha256_vtable, key, key_len);
    br_hmac_init(&h, &k, 0);
    br_hmac_update(&h, msg, msg_len);
    br_hmac_out(&h, out);
    mssl_cleanse(&k, sizeof k);
    mssl_cleanse(&h, sizeof h);
}

void mssl_hkdf_extract(const void* salt, size_t salt_len, const void* ikm, size_t ikm_len,
                       uint8_t out[32]) {
    static const uint8_t zero[32];
    if (!salt || !salt_len) { salt = zero; salt_len = sizeof zero; }
    mssl_hmac_sha256(salt, salt_len, ikm, ikm_len, out);
}

int mssl_hkdf_expand_label(const uint8_t secret[32], const char* label,
                           const void* context, size_t context_len,
                           uint8_t* out, size_t out_len) {
    uint8_t info[32 + 4 + 6 + 32 + 32 + 1], t[32];
    size_t label_len = strlen(label), n = 0, done = 0;
    if (label_len > 32 || context_len > 32 || out_len > 255) {
        memset(out, 0, out_len);
        return 0;
    }
    /* info[0..31] holds T(i-1) from the second round on. */
    uint8_t* p = info + 32;
    p[n++] = (uint8_t)(out_len >> 8);
    p[n++] = (uint8_t)out_len;
    p[n++] = (uint8_t)(6 + label_len);
    memcpy(p + n, "tls13 ", 6); n += 6;
    memcpy(p + n, label, label_len); n += label_len;
    p[n++] = (uint8_t)context_len;
    if (context_len) { memcpy(p + n, context, context_len); n += context_len; }

    for (uint8_t i = 1; done < out_len; i++) {
        p[n] = i;
        if (i == 1) mssl_hmac_sha256(secret, 32, p, n + 1, t);
        else mssl_hmac_sha256(secret, 32, info, 32 + n + 1, t);
        memcpy(info, t, 32);
        size_t take = out_len - done < 32 ? out_len - done : 32;
        memcpy(out + done, t, take);
        done += take;
    }
    mssl_cleanse(info, sizeof info);
    mssl_cleanse(t, sizeof t);
    return 1;
}

int mssl_x25519(uint8_t out[32], const uint8_t scalar[32], const uint8_t point[32]) {
    uint8_t k[32], u[32], any = 0;
    memcpy(u, point, 32);
    /* BearSSL reads the scalar big-endian and clamps it itself. */
    for (int i = 0; i < 32; i++) k[i] = scalar[31 - i];
    uint32_t ok = br_ec_c25519_m64.mul(u, 32, k, 32, BR_EC_curve25519);
    for (int i = 0; i < 32; i++) any |= u[i];
    memcpy(out, u, 32);
    mssl_cleanse(k, sizeof k);
    mssl_cleanse(u, sizeof u);
    return ok == 1 && any != 0;
}

void mssl_x25519_public(uint8_t out[32], const uint8_t scalar[32]) {
    static const uint8_t base[32] = {9};
    (void)mssl_x25519(out, scalar, base);
}

int mssl_equal(const void* a, const void* b, size_t n) {
    const volatile uint8_t *x = a, *y = b;
    uint8_t diff = 0;
    while (n--) diff |= (uint8_t)(*x++ ^ *y++);
    return diff == 0;
}
