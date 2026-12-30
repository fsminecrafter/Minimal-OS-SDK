/* Random inputs through MinimaSSL and OpenSSL must give the same answers.
 * Built by test.sh against the host's OpenSSL; our own openssl/ headers are
 * kept out of the way by not adding -I include. */
#include <openssl/evp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../include/minimaSSL/tls13_kdf.h"
#include "../include/minimaSSL/tls_gcm.h"
#include "../src/crypto.h"

#define ROUNDS 3000
static uint8_t key[32], iv[12], aad[64], pt[5000], ours[5000], theirs[5000], tag[16], tag2[16];

static void fill(uint8_t* p, size_t n) { while (n--) *p++ = (uint8_t)(rand() >> 7); }

static void die(const char* what, int i) { printf("FAIL %s, round %d\n", what, i); exit(1); }

int main(void) {
    srand(1);
    for (int i = 0; i < ROUNDS; i++) {
        int n = rand() % (i % 50 ? 200 : 5000), an = rand() % 65, l;
        fill(key, 32); fill(iv, 12); fill(aad, 64); fill(pt, (size_t)n);

        for (int bits = 128; bits <= 256; bits += 128) {
            EVP_CIPHER_CTX* c = EVP_CIPHER_CTX_new();
            EVP_EncryptInit_ex(c, bits == 128 ? EVP_aes_128_gcm() : EVP_aes_256_gcm(), NULL, key, iv);
            if (an) EVP_EncryptUpdate(c, NULL, &l, aad, an);
            EVP_EncryptUpdate(c, theirs, &l, pt, n);
            EVP_EncryptFinal_ex(c, theirs + l, &l);
            EVP_CIPHER_CTX_ctrl(c, EVP_CTRL_GCM_GET_TAG, 16, tag2);
            EVP_CIPHER_CTX_free(c);
            if (bits == 128) mssl_aes128_gcm_encrypt_aad(key, iv, aad, (size_t)an, pt, (size_t)n, ours, tag);
            else mssl_aes256_gcm_encrypt_aad(key, iv, aad, (size_t)an, pt, (size_t)n, ours, tag);
            if (memcmp(ours, theirs, (size_t)n) || memcmp(tag, tag2, 16)) die("AES-GCM", i);
        }

        uint8_t md[32], md2[32];
        dlr_sha256(pt, (size_t)n, md);
        EVP_Digest(pt, (size_t)n, md2, NULL, EVP_sha256(), NULL);
        if (memcmp(md, md2, 32)) die("SHA-256", i);

        if (i % 10 == 0) {
            uint8_t a[32], b[32], pub[32], s1[32], s2[32];
            size_t sl = 32;
            fill(a, 32); fill(b, 32);
            mssl_x25519_public(pub, b);
            EVP_PKEY* pa = EVP_PKEY_new_raw_private_key(EVP_PKEY_X25519, NULL, a, 32);
            EVP_PKEY* pb = EVP_PKEY_new_raw_public_key(EVP_PKEY_X25519, NULL, pub, 32);
            EVP_PKEY_CTX* x = EVP_PKEY_CTX_new(pa, NULL);
            EVP_PKEY_derive_init(x); EVP_PKEY_derive_set_peer(x, pb); EVP_PKEY_derive(x, s2, &sl);
            if (!mssl_x25519(s1, a, pub) || memcmp(s1, s2, 32)) die("X25519", i);
            EVP_PKEY_CTX_free(x); EVP_PKEY_free(pa); EVP_PKEY_free(pb);
        }
    }
    printf("same as OpenSSL in %d rounds\n", ROUNDS);
    return 0;
}
