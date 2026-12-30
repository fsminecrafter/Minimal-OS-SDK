#ifndef MINIMASSL_TLS13_KDF_H
#define MINIMASSL_TLS13_KDF_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The key schedule pieces of TLS 1.3 with SHA-256 (RFC 8446, section 7.1). */
void mssl_hmac_sha256(const void* key, size_t key_len, const void* msg, size_t msg_len,
                      uint8_t out[32]);
/* salt == NULL: 32 zero bytes. */
void mssl_hkdf_extract(const void* salt, size_t salt_len, const void* ikm, size_t ikm_len,
                       uint8_t out[32]);
/* HKDF-Expand-Label; `label` without the "tls13 " prefix (at most 32
 * characters), context at most 32 bytes, out_len at most 255.
 * Returns 1, or 0 if one of these limits is broken (out is zeroed). */
int mssl_hkdf_expand_label(const uint8_t secret[32], const char* label,
                           const void* context, size_t context_len,
                           uint8_t* out, size_t out_len);

/* X25519 (RFC 7748), constant time. Returns 1, or 0 when the result is all
 * zero (the peer sent a low-order point): the handshake must then stop. */
int mssl_x25519(uint8_t out[32], const uint8_t scalar[32], const uint8_t point[32]);
void mssl_x25519_public(uint8_t out[32], const uint8_t scalar[32]);

/* Constant-time compare: 1 when equal. */
int mssl_equal(const void* a, const void* b, size_t n);
/* Zeroization the optimizer cannot remove. */
void mssl_cleanse(void* p, size_t n);

#ifdef __cplusplus
}
#endif
#endif
