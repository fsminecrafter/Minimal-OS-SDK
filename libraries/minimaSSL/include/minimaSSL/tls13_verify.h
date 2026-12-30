#ifndef MINIMASSL_TLS13_VERIFY_H
#define MINIMASSL_TLS13_VERIFY_H

#include "minimaSSL/x509.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Checks a TLS 1.3 server CertificateVerify signature (RFC 8446, 4.4.3)
 * with the key of the chain mssl_x509_verify() just accepted.
 * scheme: 0x0403 and 0x0503 (ECDSA P-256/SHA-256, P-384/SHA-384), 0x0804,
 * 0x0805, 0x0806 (RSA-PSS with SHA-256/384/512).
 * transcript_hash: SHA-256 of the handshake up to and with Certificate. */
mssl_result mssl_tls13_verify_signature(const mssl_x509* x, uint16_t scheme,
                                        const uint8_t transcript_hash[32],
                                        const uint8_t* sig, size_t sig_len);

#ifdef __cplusplus
}
#endif
#endif
