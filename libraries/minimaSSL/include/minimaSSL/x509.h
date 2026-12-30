#ifndef MINIMASSL_X509_H
#define MINIMASSL_X509_H

/*
 * Server certificate checks for TLS clients, on BearSSL's X.509 engine.
 *
 * mssl_x509_verify() answers one question: does this chain prove, to a root
 * we trust, that its first certificate belongs to `host` right now? Then
 * mssl_tls13_verify_signature() (tls13_verify.h) proves that the server
 * holds that certificate's private key. A client needs BOTH.
 *
 * Checked: signatures (RSA of 2048 bits and up, or ECDSA on P-256/P-384,
 * with SHA-256/384/512; never SHA-1 or MD5), dates, CA flags, key usage,
 * path length and the host name (subjectAltName; the common name only when
 * the certificate has no DNS names at all). A critical extension that is
 * not understood is an error.
 * Not checked: revocation (CRL, OCSP), certificate transparency, extended
 * key usage, IP address names, and name constraints not marked critical.
 */

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    MSSL_OK = 0,
    MSSL_ERR_PARAM,         /* bad arguments; no certificates; empty host */
    MSSL_ERR_BAD_CERT,      /* malformed, or uses something unsupported */
    MSSL_ERR_UNTRUSTED,     /* does not lead to a trusted root */
    MSSL_ERR_HOSTNAME,      /* is for some other host */
    MSSL_ERR_DATE,          /* expired or not valid yet (or a wrong clock) */
    MSSL_ERR_CLOCK,         /* the clock is not set, so dates mean nothing */
    MSSL_ERR_WEAK_KEY,      /* RSA key too short */
    MSSL_ERR_SIGNATURE      /* a signature is wrong */
} mssl_result;

/* Short English text for an error, for people. */
const char* mssl_strerror(mssl_result r);

typedef struct {
    const uint8_t* der;
    size_t len;
} mssl_cert;

/* A list of trusted roots, as made by tools/make_roots.py. `anchors` is an
 * array of BearSSL's br_x509_trust_anchor. */
typedef struct {
    const void* anchors;
    size_t count;
    const char* source;     /* where and when the list came from */
} mssl_root_list;

/* Mozilla's roots for web servers (src/roots_data.c). */
extern const mssl_root_list mssl_mozilla_roots;

/* Working memory, about 4 KiB: allocate it, do not put it on a kernel
 * stack. Holds the server's public key after a successful verify. */
typedef struct {
    uint64_t opaque[512];
} mssl_x509;

/* chain[0] is the server's certificate, each next one signed the previous.
 * unix_time: seconds since 1970. Times before 2026 are MSSL_ERR_CLOCK. */
mssl_result mssl_x509_verify(mssl_x509* x, const mssl_cert* chain, size_t count,
                             const char* host, uint64_t unix_time,
                             const mssl_root_list* roots);

#ifdef __cplusplus
}
#endif
#endif
