#include <openssl/evp.h>
#include <openssl/sha.h>
#include <openssl/rand.h>
#include <minimaSSL/drbg.h>
#include <minimaSSL/tls_gcm.h>
#include <minimaSSL/tls13_kdf.h>
#include "crypto.h"
#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static void tohex(const unsigned char* b, int n, char* o) {
    static const char* d = "0123456789abcdef";
    for (int i = 0; i < n; i++) { o[2*i] = d[b[i] >> 4]; o[2*i+1] = d[b[i] & 15]; }
    o[2*n] = 0;
}

static int seal(const unsigned char* key, const unsigned char* iv,
                const unsigned char* aad, int aadl,
                const unsigned char* pt, int ptl, int chunk,
                unsigned char* ct, unsigned char* tag) {
    EVP_CIPHER_CTX* c = EVP_CIPHER_CTX_new();
    int ok = 0, l = 0, tot = 0;
    if (!c) return 0;
    if (!EVP_EncryptInit_ex(c, EVP_aes_256_gcm(), NULL, NULL, NULL)) goto out;
    if (!EVP_CIPHER_CTX_ctrl(c, EVP_CTRL_GCM_SET_IVLEN, 12, NULL)) goto out;
    if (!EVP_EncryptInit_ex(c, NULL, NULL, key, iv)) goto out;
    if (aadl && !EVP_EncryptUpdate(c, NULL, &l, aad, aadl)) goto out;
    for (int o = 0; o < ptl; o += chunk) {
        int n = (ptl - o < chunk) ? ptl - o : chunk;
        if (!EVP_EncryptUpdate(c, ct + tot, &l, pt + o, n)) goto out;
        tot += l;
    }
    if (!EVP_EncryptFinal_ex(c, ct + tot, &l)) goto out;
    ok = EVP_CIPHER_CTX_ctrl(c, EVP_CTRL_GCM_GET_TAG, 16, tag);
out:
    EVP_CIPHER_CTX_free(c);
    return ok;
}

static int unseal(const unsigned char* key, const unsigned char* iv,
                  const unsigned char* aad, int aadl,
                  const unsigned char* ct, int ctl, int chunk,
                  const unsigned char* tag, unsigned char* pt) {
    EVP_CIPHER_CTX* c = EVP_CIPHER_CTX_new();
    unsigned char t[16];
    int ok = 0, l = 0, tot = 0;
    if (!c) return 0;
    memcpy(t, tag, 16);
    if (!EVP_DecryptInit_ex(c, EVP_aes_256_gcm(), NULL, key, iv)) goto out;
    if (aadl && !EVP_DecryptUpdate(c, NULL, &l, aad, aadl)) goto out;
    for (int o = 0; o < ctl; o += chunk) {
        int n = (ctl - o < chunk) ? ctl - o : chunk;
        if (!EVP_DecryptUpdate(c, pt + tot, &l, ct + o, n)) goto out;
        tot += l;
    }
    if (!EVP_CIPHER_CTX_ctrl(c, EVP_CTRL_GCM_SET_TAG, 16, t)) goto out;
    ok = EVP_DecryptFinal_ex(c, pt + tot, &l);
out:
    EVP_CIPHER_CTX_free(c);
    return ok;
}

static void unhex(const char* h, unsigned char* o) {
    for (; h[0] && h[1]; h += 2) { unsigned v; sscanf(h, "%2x", &v); *o++ = (unsigned char)v; }
}

static int is_hex(const unsigned char* b, int n, const char* want) {
    char h[600];
    tohex(b, n, h);
    return strcmp(h, want) == 0;
}

static int all_zero(const unsigned char* b, size_t n) {
    unsigned char x = 0;
    while (n--) x |= *b++;
    return x == 0;
}

/* AES-128-GCM with associated data: GCM spec test case 4. */
static void test_gcm128(void) {
    static const char* CT = "42831ec2217774244b7221b784d0d49ce3aa212f2c02a4e035c17e2329aca12e"
                            "21d514b25466931c7d8f6a5aac84aa051ba30b396a0aac973d58e091";
    unsigned char k[16], iv[12], aad[20], pt[60], buf[60], tag[16];
    unhex("feffe9928665731c6d6a8f9467308308", k);
    unhex("cafebabefacedbaddecaf888", iv);
    unhex("feedfacedeadbeeffeedfacedeadbeefabaddad2", aad);
    unhex("d9313225f88406e5a55909c5aff5269a86a7a9531534f7da2e4c303d8a318a72"
          "1c3c0c95956809532fcf0e2449a6b525b16aedf5aa0de657ba637b39", pt);
    memcpy(buf, pt, 60);
    mssl_aes128_gcm_encrypt_aad(k, iv, aad, 20, buf, 60, buf, tag);      /* in place */
    CHECK(is_hex(buf, 60, CT));
    CHECK(is_hex(tag, 16, "5bc94fbc3221a5db94fae95ae7121a47"));
    CHECK(mssl_aes128_gcm_decrypt_aad(k, iv, aad, 20, buf, 60, tag, buf));
    CHECK(memcmp(buf, pt, 60) == 0);

    mssl_aes128_gcm_encrypt_aad(k, iv, aad, 20, pt, 60, buf, tag);
    for (int bit = 0; bit < 128; bit++) {                /* every tag bit counts */
        unsigned char out[60];
        tag[bit / 8] ^= (unsigned char)(1 << (bit % 8));
        memset(out, 0xaa, sizeof out);
        CHECK(!mssl_aes128_gcm_decrypt_aad(k, iv, aad, 20, buf, 60, tag, out));
        CHECK(all_zero(out, 60));                        /* nothing leaks out */
        tag[bit / 8] ^= (unsigned char)(1 << (bit % 8));
    }
}

/* AES-256 one-shot and frame functions, in place too. */
static void test_gcm256(void) {
    unsigned char key[32], pt[1000], frame[1028], back[1028];
    CHECK(RAND_bytes(key, 32));
    for (int i = 0; i < 1000; i++) pt[i] = (unsigned char)(i * 13);
    for (size_t n = 0; n <= 1000; n += (n < 40 ? 1 : 97)) {
        CHECK(RAND_bytes(frame, 12));
        CHECK(dlr_seal(key, pt, n, frame) == n + 28);
        CHECK(dlr_open(key, frame, n + 28, back) == (long)n && memcmp(back, pt, n) == 0);
        memcpy(back, frame, n + 28);
        CHECK(dlr_aes256_gcm_decrypt(key, back, back + 12, n, back + 12 + n, back + 12));
        CHECK(memcmp(back + 12, pt, n) == 0);
        frame[n / 2] ^= 0x40;
        CHECK(dlr_open(key, frame, n + 28, back) == -1);
    }
    CHECK(dlr_open(key, frame, 27, back) == -1);
}

static void test_kdf(void) {
    unsigned char a[32], b[32], c[32], o[64];
    /* RFC 4231 test case 2 */
    mssl_hmac_sha256("Jefe", 4, "what do ya want for nothing?", 28, a);
    CHECK(is_hex(a, 32, "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843"));
    /* RFC 8448, section 3: early secret, then derive "derived" and handshake keys */
    memset(b, 0, 32);
    mssl_hkdf_extract(NULL, 0, b, 32, a);
    CHECK(is_hex(a, 32, "33ad0a1c607ec03b09e6cd9893680ce210adf300aa1f2660e1b22e10f170f92a"));
    SHA256((const unsigned char*)"", 0, b);
    CHECK(mssl_hkdf_expand_label(a, "derived", b, 32, c, 32));
    CHECK(is_hex(c, 32, "6f2615a108c702c5678f54fc9dbab69716c076189c48250cebeac3576c3611ba"));
    unhex("b67b7d690cc16c4e75e54213cb2d37b4e9c912bcded9105d42befd59d391ad38", a);
    CHECK(mssl_hkdf_expand_label(a, "key", NULL, 0, o, 16));
    CHECK(is_hex(o, 16, "3fce516009c21727d0f2e4e86ee403bc"));
    CHECK(mssl_hkdf_expand_label(a, "iv", NULL, 0, o, 12));
    CHECK(is_hex(o, 12, "5d313eb2671276ee13000b30"));
    CHECK(mssl_hkdf_expand_label(a, "x", NULL, 0, o, 64));       /* more than one block */
    CHECK(!mssl_hkdf_expand_label(a, "a label that is much longer than allowed", NULL, 0, o, 16));
}

static void test_x25519(void) {
    unsigned char k[32], u[32], o[32], o2[32], pa[32], pb[32];
    /* RFC 7748, section 5.2 and 6.1 */
    unhex("a546e36bf0527c9d3b16154b82465edd62144c0ac1fc5a18506a2244ba449ac4", k);
    unhex("e6db6867583030db3594c1a424b15f7c726624ec26b3353b10a903a6d0ab1c4c", u);
    CHECK(mssl_x25519(o, k, u));
    CHECK(is_hex(o, 32, "c3da55379de9c6908e94ea4df28d084f32eccf03491c71f754b4075577a28552"));
    unhex("77076d0a7318a57d3c16c17251b26645df4c2f87ebc0992ab177fba51db92c2a", k);
    unhex("5dab087e624a8a4b79e17f8b83800ee66f3bb1292618b6fd1c2f8b27ff88e0eb", u);
    mssl_x25519_public(pa, k);
    mssl_x25519_public(pb, u);
    CHECK(is_hex(pa, 32, "8520f0098930a754748b7ddcb43ef75a0dbf3a0d26381af4eba4a98eaa9b4e6a"));
    CHECK(mssl_x25519(o, k, pb) && mssl_x25519(o2, u, pa) && mssl_equal(o, o2, 32));
    CHECK(is_hex(o, 32, "4a5d9d5ba4ce2de1728e3bf480350f25e07e21c947d19e3376f09b3c1e161742"));
    /* Low-order points give a zero secret and must be refused. */
    memset(u, 0, 32);  CHECK(!mssl_x25519(o, k, u));
    u[0] = 1;          CHECK(!mssl_x25519(o, k, u));
}

static void test_drbg(void) {
    /* A zero key gives the ChaCha20 key stream of RFC 8439, A.1, vectors
     * 1 (its first half becomes the next key) and 2 (the output). */
    mssl_drbg d = {{0}}, e;
    unsigned char a[64], b[200], c[200];
    mssl_drbg_generate(&d, a, 64);
    CHECK(is_hex(d.key, 32, "76b8e0ada0f13d90405d6ae55386bd28bdd219b8a08ded1aa836efcc8b770dc7"));
    CHECK(is_hex(a, 64, "9f07e7be5551387a98ba977c732d080dcb0f29a048e3656912c6533e32ee7aed"
                        "29b721769ce64e43d57133b074d839d531ed1f28510afb45ace10a1f4b794d6f"));
    e = d;
    mssl_drbg_generate(&d, b, 200);
    mssl_drbg_generate(&e, c, 200);
    CHECK(memcmp(b, c, 200) == 0);              /* same state, same numbers */
    mssl_drbg_generate(&d, c, 200);
    CHECK(memcmp(b, c, 200) != 0);              /* never the same twice */
    e = d;
    mssl_drbg_add(&e, "x", 1);
    mssl_drbg_generate(&d, b, 32);
    mssl_drbg_generate(&e, c, 32);
    CHECK(memcmp(b, c, 32) != 0);               /* input changes the output */
}

int main(void) {
    test_drbg();
    test_gcm128();
    test_gcm256();
    test_kdf();
    test_x25519();

    char hex[130];
    unsigned char md[32], key[32], iv[12], ct[256], tag[16], pt[256];

    /* SHA-256("abc") */
    SHA256((const unsigned char*)"abc", 3, md);
    tohex(md, 32, hex);
    CHECK(strcmp(hex, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") == 0);

    /* GCM spec test cases 13 and 14 (AES-256, zero key/IV) */
    memset(key, 0, 32); memset(iv, 0, 12);
    memset(pt, 0, 16);
    CHECK(seal(key, iv, NULL, 0, NULL, 0, 1, ct, tag));
    tohex(tag, 16, hex);
    CHECK(strcmp(hex, "530f8afbc74536b9a963b4f1c4cb738b") == 0);

    CHECK(seal(key, iv, NULL, 0, pt, 16, 16, ct, tag));
    tohex(ct, 16, hex);
    CHECK(strcmp(hex, "cea7403d4d606b6e074ec5d3baf39d18") == 0);
    tohex(tag, 16, hex);
    CHECK(strcmp(hex, "d0d1c8a799996bf0265b98b5d48ab919") == 0);

    /* Chunking must not change the result; tampering must be rejected. */
    unsigned char msg[100], aad[20], ct1[100], ct2[100], t1[16], t2[16], back[100];
    CHECK(RAND_bytes(key, 32) && RAND_bytes(iv, 12));
    for (int i = 0; i < 100; i++) msg[i] = (unsigned char)(i * 7 + 3);
    for (int i = 0; i < 20; i++)  aad[i] = (unsigned char)(i + 1);

    CHECK(seal(key, iv, aad, 20, msg, 100, 100, ct1, t1));
    CHECK(seal(key, iv, aad, 20, msg, 100, 7,   ct2, t2));
    CHECK(memcmp(ct1, ct2, 100) == 0 && memcmp(t1, t2, 16) == 0);

    CHECK(unseal(key, iv, aad, 20, ct1, 100, 13, t1, back));
    CHECK(memcmp(back, msg, 100) == 0);

    ct1[50] ^= 1;   CHECK(!unseal(key, iv, aad, 20, ct1, 100, 13, t1, back)); ct1[50] ^= 1;
    aad[3] ^= 1;    CHECK(!unseal(key, iv, aad, 20, ct1, 100, 13, t1, back)); aad[3] ^= 1;
    t1[15] ^= 1;    CHECK(!unseal(key, iv, aad, 20, ct1, 100, 13, t1, back));

    printf(fails ? "%d FAILURE(S)\n" : "all ok\n", fails);
    return fails != 0;
}
