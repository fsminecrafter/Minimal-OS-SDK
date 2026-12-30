# MinimaSSL

The cryptography library of [Minimal-OS](https://github.com/fsminecrafter/Minimal-OS).
It has a small OpenSSL-like API for apps, and what the kernel needs to make
safe HTTPS connections.

| Header | What it has |
| --- | --- |
| `openssl/evp.h` | AES-256-GCM with the `EVP_*` calls |
| `openssl/sha.h` | SHA-256 |
| `openssl/rand.h` | `RAND_bytes()` |
| `minimaSSL/drbg.h` | A random number generator for the kernel |
| `minimaSSL/tls_gcm.h` | AES-128-GCM with associated data |
| `minimaSSL/tls13_kdf.h` | HMAC, HKDF and X25519 for TLS 1.3 |
| `minimaSSL/x509.h` | Certificate chain, host name and date checks |
| `minimaSSL/tls13_verify.h` | The server's TLS 1.3 signature |

AES, GCM, X25519, RSA, ECDSA and the certificate parser are
[BearSSL](https://www.bearssl.org/), unchanged, in `src/bearssl`.
Read [SECURITY.md](SECURITY.md) before you rely on this library.

## Test

```bash
bash test.sh
```

It needs gcc or clang, Python 3 and OpenSSL with its headers. The checks run
with AddressSanitizer and UBSan. `bash tests/fuzz.sh 60` then fuzzes the
certificate code for a minute (clang).

## Update the trusted roots

```bash
python3 tools/make_roots.py /usr/share/ca-certificates/mozilla/*.crt --source "Mozilla CA list, ca-certificates VERSION" -o src/roots_data.c
```

Do this for every Minimal-OS release. Do not use `/etc/ssl/certs`: it can hold
roots added on that one computer, and Minimal-OS would then trust them too.

## Licence

GPL-3.0 (`LICENSE`). `src/bearssl` is MIT (`src/bearssl/LICENSE.txt`).
