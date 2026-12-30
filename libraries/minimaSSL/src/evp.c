#include <openssl/evp.h>
#include <stdlib.h>
#include <string.h>
#include "bearssl/bearssl.h"
#include "mssl_core.h"

#define GCM_IV_LEN   12
#define GCM_TAG_LEN  16
/* SP 800-38D limits: 2^36-32 bytes of ciphertext, AAD < 2^61 bytes. */
#define GCM_MAX_MSG_BYTES (((uint64_t)1 << 36) - 32)
#define GCM_MAX_AAD_BYTES ((uint64_t)1 << 61)

enum { PH_NONE = 0, PH_AAD, PH_DATA, PH_DONE };

struct evp_cipher_st { const char* name; };
static const struct evp_cipher_st g_aes_256_gcm = { "AES-256-GCM" };

struct evp_cipher_ctx_st {
    int cipher_set, key_set, iv_set;
    int encrypt;
    int phase;
    int tag_set;     /* decrypt: caller supplied an expected tag */
    int tag_valid;   /* encrypt: tag has been computed */

    br_aes_ct64_ctr_keys aes;   /* constant time: no key-dependent lookups */
    br_gcm_context gcm;         /* points at `aes`: never copy this struct */

    uint8_t iv[GCM_IV_LEN];
    uint8_t tag[GCM_TAG_LEN];     /* computed tag (encrypt) */
    uint8_t tag_in[GCM_TAG_LEN];  /* expected tag (decrypt) */

    uint64_t aad_len, ct_len;
};

const EVP_CIPHER* EVP_aes_256_gcm(void) { return &g_aes_256_gcm; }

EVP_CIPHER_CTX* EVP_CIPHER_CTX_new(void) {
    EVP_CIPHER_CTX* c = (EVP_CIPHER_CTX*)malloc(sizeof *c);
    if (c) memset(c, 0, sizeof *c);
    return c;
}

void EVP_CIPHER_CTX_free(EVP_CIPHER_CTX* c) {
    if (!c) return;
    mssl_cleanse(c, sizeof *c);
    free(c);
}

int EVP_CIPHER_CTX_reset(EVP_CIPHER_CTX* c) {
    if (!c) return 0;
    mssl_cleanse(c, sizeof *c);
    return 1;
}

int EVP_CIPHER_CTX_set_padding(EVP_CIPHER_CTX* c, int pad) {
    (void)pad;
    return c != NULL;
}

/* Begins a fresh message. Requires key and IV. */
static void start_message(EVP_CIPHER_CTX* c) {
    br_gcm_reset(&c->gcm, c->iv, GCM_IV_LEN);
    c->aad_len   = 0;
    c->ct_len    = 0;
    c->tag_valid = 0;
    c->phase     = PH_AAD;
}

static int init_ex(EVP_CIPHER_CTX* c, const EVP_CIPHER* cipher,
                   const unsigned char* key, const unsigned char* iv, int enc) {
    if (!c) return 0;

    if (cipher) {
        if (cipher != &g_aes_256_gcm) return 0;
        mssl_cleanse(c, sizeof *c);          /* new cipher == fresh context */
        c->cipher_set = 1;
    } else if (!c->cipher_set) {
        return 0;
    }

    /* Flipping direction in the middle of a message would be nonsense. */
    if (!cipher && !key && !iv && c->encrypt != enc &&
        (c->phase == PH_AAD || c->phase == PH_DATA)) {
        return 0;
    }
    c->encrypt = enc;

    if (key) {
        br_aes_ct64_ctr_init(&c->aes, key, 32);
        br_gcm_init(&c->gcm, &c->aes.vtable, br_ghash_ctmul64);
        c->key_set = 1;
    }
    if (iv) {
        memcpy(c->iv, iv, GCM_IV_LEN);
        c->iv_set = 1;
    }
    if ((key || iv) && c->key_set && c->iv_set) start_message(c);
    return 1;
}

int EVP_EncryptInit_ex(EVP_CIPHER_CTX* c, const EVP_CIPHER* cipher, void* impl,
                       const unsigned char* key, const unsigned char* iv) {
    (void)impl;
    return init_ex(c, cipher, key, iv, 1);
}

int EVP_DecryptInit_ex(EVP_CIPHER_CTX* c, const EVP_CIPHER* cipher, void* impl,
                       const unsigned char* key, const unsigned char* iv) {
    (void)impl;
    return init_ex(c, cipher, key, iv, 0);
}

/* True if [out,out+n) and [in,in+n) overlap without being identical. */
static int partial_overlap(const uint8_t* out, const uint8_t* in, size_t n) {
    if (out == in || n == 0) return 0;
    uintptr_t o = (uintptr_t)out, i = (uintptr_t)in;
    return (o < i) ? ((i - o) < n) : ((o - i) < n);
}

static int gcm_update(EVP_CIPHER_CTX* c, int want_enc, unsigned char* out,
                      int* outl, const unsigned char* in, int inl) {
    if (!c || !outl) return 0;
    *outl = 0;
    if (!c->cipher_set || c->encrypt != want_enc) return 0;
    if (c->phase != PH_AAD && c->phase != PH_DATA) return 0;
    if (inl < 0) return 0;
    if (inl == 0) return 1;
    if (!in) return 0;
    size_t n = (size_t)inl;

    if (!out) {                                   /* AAD */
        if (c->phase != PH_AAD) return 0;         /* AAD after data is illegal */
        if (c->aad_len > GCM_MAX_AAD_BYTES - n) return 0;
        br_gcm_aad_inject(&c->gcm, in, n);
        c->aad_len += n;
        *outl = inl;
        return 1;
    }

    if (c->ct_len > GCM_MAX_MSG_BYTES - n) return 0;
    if (partial_overlap(out, in, n)) return 0;

    if (c->phase == PH_AAD) {
        br_gcm_flip(&c->gcm);
        c->phase = PH_DATA;
    }

    if (out != in) memcpy(out, in, n);
    br_gcm_run(&c->gcm, c->encrypt, out, n);

    c->ct_len += n;
    *outl = inl;
    return 1;
}

int EVP_EncryptUpdate(EVP_CIPHER_CTX* c, unsigned char* out, int* outl,
                      const unsigned char* in, int inl) {
    return gcm_update(c, 1, out, outl, in, inl);
}

int EVP_DecryptUpdate(EVP_CIPHER_CTX* c, unsigned char* out, int* outl,
                      const unsigned char* in, int inl) {
    return gcm_update(c, 0, out, outl, in, inl);
}

static int gcm_final(EVP_CIPHER_CTX* c, int want_enc, int* outl) {
    if (!c || !outl) return 0;
    *outl = 0;
    if (!c->cipher_set || c->encrypt != want_enc) return 0;
    if (c->phase != PH_AAD && c->phase != PH_DATA) return 0;

    if (c->phase == PH_AAD) br_gcm_flip(&c->gcm);
    c->phase = PH_DONE;

    int ok = 1;
    if (want_enc) {
        br_gcm_get_tag(&c->gcm, c->tag);
        c->tag_valid = 1;
    } else {
        /* br_gcm_check_tag() compares in constant time. */
        ok = br_gcm_check_tag(&c->gcm, c->tag_in) == 1 && c->tag_set;
        c->tag_set = 0;
        mssl_cleanse(c->tag_in, sizeof c->tag_in);
    }
    return ok;
}

int EVP_EncryptFinal_ex(EVP_CIPHER_CTX* c, unsigned char* out, int* outl) {
    (void)out;
    return gcm_final(c, 1, outl);
}

int EVP_DecryptFinal_ex(EVP_CIPHER_CTX* c, unsigned char* out, int* outl) {
    (void)out;
    return gcm_final(c, 0, outl);
}

int EVP_CIPHER_CTX_ctrl(EVP_CIPHER_CTX* c, int type, int arg, void* ptr) {
    if (!c || !c->cipher_set) return 0;
    switch (type) {
        case EVP_CTRL_AEAD_SET_IVLEN:
            return arg == GCM_IV_LEN;
        case EVP_CTRL_AEAD_GET_TAG:
            if (!c->encrypt || c->phase != PH_DONE || !c->tag_valid) return 0;
            if (arg != GCM_TAG_LEN || !ptr) return 0;
            memcpy(ptr, c->tag, GCM_TAG_LEN);
            return 1;
        case EVP_CTRL_AEAD_SET_TAG:
            if (c->encrypt || arg != GCM_TAG_LEN || !ptr) return 0;
            memcpy(c->tag_in, ptr, GCM_TAG_LEN);
            c->tag_set = 1;
            return 1;
        default:
            return 0;
    }
}
