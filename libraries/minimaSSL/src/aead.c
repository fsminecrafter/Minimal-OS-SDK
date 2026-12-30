/*
 * One-shot AES-GCM (128 and 256 bit keys) on BearSSL's constant-time
 * AES (aes_ct64) and GHASH (ghash_ctmul64): no table lookups indexed by
 * key or data, so no cache timing leak.
 */
#include <string.h>
#include "bearssl/bearssl.h"
#include "crypto.h"
#include "minimaSSL/tls_gcm.h"
#include "mssl_core.h"

/* SP 800-38D: at most 2^36 - 32 bytes under one IV. */
#define GCM_MAX_BYTES (((uint64_t)1 << 36) - 32)

typedef struct {
    br_aes_ct64_ctr_keys aes;
    br_gcm_context gcm;
} gcm_state;

static void gcm_begin(gcm_state* s, const uint8_t* key, size_t key_len, const uint8_t iv[12],
                      const uint8_t* aad, size_t aad_len) {
    br_aes_ct64_ctr_init(&s->aes, key, key_len);
    br_gcm_init(&s->gcm, &s->aes.vtable, br_ghash_ctmul64);
    br_gcm_reset(&s->gcm, iv, 12);
    if (aad_len) br_gcm_aad_inject(&s->gcm, aad, aad_len);
    br_gcm_flip(&s->gcm);
}

static void gcm_seal(const uint8_t* key, size_t key_len, const uint8_t iv[12],
                     const uint8_t* aad, size_t aad_len, const uint8_t* pt, size_t len,
                     uint8_t* ct, uint8_t tag[16]) {
    gcm_state s;
    gcm_begin(&s, key, key_len, iv, aad, aad_len);
    if (len) {
        if (ct != pt) memmove(ct, pt, len);
        br_gcm_run(&s.gcm, 1, ct, len);
    }
    br_gcm_get_tag(&s.gcm, tag);
    mssl_cleanse(&s, sizeof s);
}

static int gcm_open(const uint8_t* key, size_t key_len, const uint8_t iv[12],
                    const uint8_t* aad, size_t aad_len, const uint8_t* ct, size_t len,
                    const uint8_t tag[16], uint8_t* pt) {
    gcm_state s;
    uint8_t want[16];
    if ((uint64_t)len > GCM_MAX_BYTES) return 0;
    memcpy(want, tag, 16);              /* pt may overlap the tag's buffer */
    gcm_begin(&s, key, key_len, iv, aad, aad_len);
    if (len) {
        if (pt != ct) memmove(pt, ct, len);
        br_gcm_run(&s.gcm, 0, pt, len);
    }
    int ok = br_gcm_check_tag(&s.gcm, want) == 1;
    if (!ok && len) mssl_cleanse(pt, len);   /* never hand out unverified data */
    mssl_cleanse(&s, sizeof s);
    return ok;
}

void dlr_aes256_gcm_encrypt(const uint8_t key[32], const uint8_t iv[12],
                            const uint8_t* pt, size_t len, uint8_t* ct, uint8_t tag[16]) {
    gcm_seal(key, 32, iv, NULL, 0, pt, len, ct, tag);
}

int dlr_aes256_gcm_decrypt(const uint8_t key[32], const uint8_t iv[12],
                           const uint8_t* ct, size_t len, const uint8_t tag[16], uint8_t* pt) {
    return gcm_open(key, 32, iv, NULL, 0, ct, len, tag, pt);
}

void mssl_aes128_gcm_encrypt_aad(const uint8_t key[16], const uint8_t iv[12],
                                 const uint8_t* aad, size_t aad_len,
                                 const uint8_t* pt, size_t len, uint8_t* ct, uint8_t tag[16]) {
    gcm_seal(key, 16, iv, aad, aad_len, pt, len, ct, tag);
}

int mssl_aes128_gcm_decrypt_aad(const uint8_t key[16], const uint8_t iv[12],
                                const uint8_t* aad, size_t aad_len,
                                const uint8_t* ct, size_t len, const uint8_t tag[16],
                                uint8_t* pt) {
    return gcm_open(key, 16, iv, aad, aad_len, ct, len, tag, pt);
}

void mssl_aes256_gcm_encrypt_aad(const uint8_t key[32], const uint8_t iv[12],
                                 const uint8_t* aad, size_t aad_len,
                                 const uint8_t* pt, size_t len, uint8_t* ct, uint8_t tag[16]) {
    gcm_seal(key, 32, iv, aad, aad_len, pt, len, ct, tag);
}

int mssl_aes256_gcm_decrypt_aad(const uint8_t key[32], const uint8_t iv[12],
                                const uint8_t* aad, size_t aad_len,
                                const uint8_t* ct, size_t len, const uint8_t tag[16],
                                uint8_t* pt) {
    return gcm_open(key, 32, iv, aad, aad_len, ct, len, tag, pt);
}

size_t dlr_seal(const uint8_t key[32], const uint8_t* pt, size_t len, uint8_t* out) {
    /* The caller fills out[0..11] with a fresh nonce first. Reusing a nonce
     * under one key destroys GCM completely. */
    dlr_aes256_gcm_encrypt(key, out, pt, len, out + DLR_GCM_IV_LEN, out + DLR_GCM_IV_LEN + len);
    return DLR_GCM_IV_LEN + len + DLR_GCM_TAG_LEN;
}

long dlr_open(const uint8_t key[32], const uint8_t* frame, size_t len, uint8_t* out) {
    if (len < DLR_GCM_IV_LEN + DLR_GCM_TAG_LEN) return -1;
    size_t ct_len = len - DLR_GCM_IV_LEN - DLR_GCM_TAG_LEN;
    const uint8_t* ct = frame + DLR_GCM_IV_LEN;
    if (!dlr_aes256_gcm_decrypt(key, frame, ct, ct_len, ct + ct_len, out)) return -1;
    return (long)ct_len;
}
