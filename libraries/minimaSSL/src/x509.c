#include <string.h>
#include "bearssl/inner.h"
#include "minimaSSL/x509.h"
#include "minimaSSL/tls13_kdf.h"
#include "minimaSSL/tls13_verify.h"

#define VERIFIED_MAGIC 0x4d53534c58353039ull
#define MIN_RSA_BYTES  256          /* 2048 bits */
#define MIN_TIME       1767225600u  /* 2026-01-01: before that the clock is wrong */
#define MAX_TIME       253402300800ull /* year 10000 */
#define MAX_CERT       65536u
#define MAX_HOST       253u

typedef struct {
    uint64_t verified;
    br_x509_minimal_context mc;
    char host[MAX_HOST + 1];
} state_t;

typedef char state_fits[sizeof(state_t) <= sizeof(mssl_x509) ? 1 : -1];

const char* mssl_strerror(mssl_result r) {
    switch (r) {
        case MSSL_OK:            return "ok";
        case MSSL_ERR_PARAM:     return "no certificate";
        case MSSL_ERR_BAD_CERT:  return "bad certificate";
        case MSSL_ERR_UNTRUSTED: return "certificate not trusted";
        case MSSL_ERR_HOSTNAME:  return "certificate is for another host";
        case MSSL_ERR_DATE:      return "certificate expired or not yet valid";
        case MSSL_ERR_CLOCK:     return "clock not set, cannot check certificate";
        case MSSL_ERR_WEAK_KEY:  return "certificate key too weak";
        case MSSL_ERR_SIGNATURE: return "bad signature";
    }
    return "certificate error";
}

static mssl_result map_error(unsigned err) {
    switch (err) {
        case 0:                           return MSSL_OK;   /* end_chain() says 0, not X509_OK */
        case BR_ERR_X509_BAD_SERVER_NAME: return MSSL_ERR_HOSTNAME;
        case BR_ERR_X509_EXPIRED:         return MSSL_ERR_DATE;
        case BR_ERR_X509_TIME_UNKNOWN:    return MSSL_ERR_CLOCK;
        case BR_ERR_X509_WEAK_PUBLIC_KEY: return MSSL_ERR_WEAK_KEY;
        case BR_ERR_X509_BAD_SIGNATURE:   return MSSL_ERR_SIGNATURE;
        case BR_ERR_X509_NOT_TRUSTED:
        case BR_ERR_X509_DN_MISMATCH:
        case BR_ERR_X509_NOT_CA:          return MSSL_ERR_UNTRUSTED;
        case BR_ERR_X509_EMPTY_CHAIN:     return MSSL_ERR_PARAM;
        default:                          return MSSL_ERR_BAD_CERT;
    }
}

mssl_result mssl_x509_verify(mssl_x509* x, const mssl_cert* chain, size_t count,
                             const char* host, uint64_t unix_time,
                             const mssl_root_list* roots) {
    if (!x) return MSSL_ERR_PARAM;
    state_t* s = (state_t*)x;
    memset(x, 0, sizeof *x);
    if (!chain || !count || !host || !roots) return MSSL_ERR_PARAM;

    /* A NULL or empty name would switch BearSSL's host check off. */
    size_t n = strlen(host);
    if (n && host[n - 1] == '.') n--;           /* "example.com." is the same host */
    if (n == 0 || n > MAX_HOST) return MSSL_ERR_PARAM;
    memcpy(s->host, host, n);
    s->host[n] = 0;
    if (unix_time < MIN_TIME || unix_time >= MAX_TIME) return MSSL_ERR_CLOCK;

    br_x509_minimal_init(&s->mc, &br_sha256_vtable, roots->anchors, roots->count);
    br_x509_minimal_set_hash(&s->mc, br_sha256_ID, &br_sha256_vtable);
    br_x509_minimal_set_hash(&s->mc, br_sha384_ID, &br_sha384_vtable);
    br_x509_minimal_set_hash(&s->mc, br_sha512_ID, &br_sha512_vtable);
    br_x509_minimal_set_rsa(&s->mc, br_rsa_i62_pkcs1_vrfy);
    br_x509_minimal_set_ecdsa(&s->mc, &br_ec_all_m31, br_ecdsa_i31_vrfy_asn1);
    br_x509_minimal_set_minrsa(&s->mc, MIN_RSA_BYTES);
    br_x509_minimal_set_time(&s->mc, (uint32_t)(unix_time / 86400u) + 719528u,
                             (uint32_t)(unix_time % 86400u));

    const br_x509_class** v = &s->mc.vtable;
    (*v)->start_chain(v, s->host);
    for (size_t i = 0; i < count; i++) {
        if (!chain[i].der || !chain[i].len || chain[i].len > MAX_CERT) return MSSL_ERR_BAD_CERT;
        (*v)->start_cert(v, (uint32_t)chain[i].len);
        (*v)->append(v, chain[i].der, chain[i].len);
        (*v)->end_cert(v);
    }
    mssl_result r = map_error((*v)->end_chain(v));
    if (r != MSSL_OK) return r;

    unsigned usages = 0;
    const br_x509_pkey* pk = (*v)->get_pkey(v, &usages);
    if (!pk || !(usages & BR_KEYTYPE_SIGN)) return MSSL_ERR_BAD_CERT;
    if (pk->key_type == BR_KEYTYPE_RSA && pk->key.rsa.nlen < MIN_RSA_BYTES)
        return MSSL_ERR_WEAK_KEY;
    s->verified = VERIFIED_MAGIC;
    return MSSL_OK;
}

mssl_result mssl_tls13_verify_signature(const mssl_x509* x, uint16_t scheme,
                                        const uint8_t transcript_hash[32],
                                        const uint8_t* sig, size_t sig_len) {
    static const char label[] = "TLS 1.3, server CertificateVerify";
    if (!x || !transcript_hash || !sig || !sig_len) return MSSL_ERR_PARAM;
    const state_t* s = (const state_t*)x;
    if (s->verified != VERIFIED_MAGIC) return MSSL_ERR_PARAM;
    const br_x509_class* const* v = &s->mc.vtable;
    const br_x509_pkey* pk = (*v)->get_pkey(v, NULL);
    if (!pk) return MSSL_ERR_PARAM;

    const br_hash_class* hash;
    int curve = 0;
    switch (scheme) {
        case 0x0403: hash = &br_sha256_vtable; curve = BR_EC_secp256r1; break;
        case 0x0503: hash = &br_sha384_vtable; curve = BR_EC_secp384r1; break;
        case 0x0804: hash = &br_sha256_vtable; break;
        case 0x0805: hash = &br_sha384_vtable; break;
        case 0x0806: hash = &br_sha512_vtable; break;
        default: return MSSL_ERR_SIGNATURE;
    }

    uint8_t pad[64], digest[64];
    size_t hash_len = br_digest_size(hash);
    br_hash_compat_context h;
    memset(pad, 0x20, sizeof pad);
    hash->init(&h.vtable);
    hash->update(&h.vtable, pad, sizeof pad);
    hash->update(&h.vtable, label, sizeof label);   /* with its zero byte */
    hash->update(&h.vtable, transcript_hash, 32);
    hash->out(&h.vtable, digest);

    uint32_t ok;
    if (curve) {
        if (pk->key_type != BR_KEYTYPE_EC || pk->key.ec.curve != curve) return MSSL_ERR_SIGNATURE;
        ok = br_ecdsa_i31_vrfy_asn1(&br_ec_all_m31, digest, hash_len, &pk->key.ec, sig, sig_len);
    } else {
        if (pk->key_type != BR_KEYTYPE_RSA) return MSSL_ERR_SIGNATURE;
        /* rsa_pss_rsae_*: MGF1 with the same hash, salt as long as the hash. */
        ok = br_rsa_i62_pss_vrfy(sig, sig_len, hash, hash, digest, hash_len, &pk->key.rsa);
    }
    return ok == 1 ? MSSL_OK : MSSL_ERR_SIGNATURE;
}
