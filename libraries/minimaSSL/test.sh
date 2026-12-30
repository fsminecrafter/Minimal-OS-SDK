#!/bin/bash
# All tests, with AddressSanitizer and UBSan. Needs gcc or clang, python3
# and OpenSSL (its command, and its headers for the comparison).
set -euo pipefail
cd "$(dirname "$0")"
out=${1:-build-test}; mkdir -p "$out"
export CC=${CC:-gcc}
export CFLAGS=${CFLAGS:--g -O1 -fsanitize=address,undefined -fno-sanitize-recover=undefined}
warn="-Wall -Wextra -Wno-unused-parameter"
$CC $CFLAGS $warn -I include -I src src/*.c src/bearssl/*.c tests/selftest.c -o "$out/selftest"
"$out/selftest"
# These objects see our headers; compare_openssl.c sees OpenSSL's.
$CC $CFLAGS $warn -c -I include -I src src/aead.c -o "$out/aead.o"
$CC $CFLAGS $warn -c -I include -I src src/tls13_kdf.c -o "$out/kdf.o"
$CC $CFLAGS $warn tests/compare_openssl.c src/crypto.c src/cleanse.c "$out/aead.o" "$out/kdf.o" \
    src/bearssl/*.c -lcrypto -o "$out/compare"
"$out/compare"
bash tests/x509.sh "$out/pki"
