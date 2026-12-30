# Security

## What you can rely on

- **AES-GCM, X25519, RSA and ECDSA** are BearSSL's constant-time code: no table
  lookups or branches that depend on a key. Decryption that fails its tag check
  leaves zeros, never unverified data.
- **`mssl_x509_verify()`** accepts a server only if its chain leads to a trusted
  root, the host name matches, every certificate is in date and every signature
  is right. RSA below 2048 bits, SHA-1 and MD5 are refused.
- **It fails closed.** No clock, no host name, an unknown critical extension or
  a malformed certificate is an error, never a pass.

A TLS client must call both `mssl_x509_verify()` and
`mssl_tls13_verify_signature()`. The first alone proves nothing: certificates
are public, so anyone can send somebody else's.

## What it does not do

- **Nobody independent has audited it.** BearSSL is well reviewed; the code
  around it, and Minimal-OS's TLS client, are checked only by our own tests.
- **No revocation** (CRL or OCSP): a stolen certificate works until it expires.
- **No certificate transparency**, and Mozilla's extra limits on some roots
  ("distrust after" dates) are not applied.
- Extended key usage is not checked, nor are name constraints that are not
  marked critical. Certificates for IP addresses are not supported.
- If a certificate has no DNS names at all, its common name is used.
- The list of roots is fixed at build time. Its source is written at the top of
  `src/roots_data.c`.
- SHA-256 in `src/crypto.c` is our own code, as is `EVP_*`'s call handling.

## For callers

- Never use a key and nonce pair twice with AES-GCM: it breaks both secrecy and
  authenticity.
- `EVP_DecryptUpdate()` gives data out before the tag is checked, as in OpenSSL.
  Use none of it until `EVP_DecryptFinal_ex()` returns 1.
- `RAND_bytes()` can fail. Check that it returns 1.

## Report a problem

Please use "Report a vulnerability" on the repository's Security tab, not a
public issue.
