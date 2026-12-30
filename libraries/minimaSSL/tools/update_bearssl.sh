#!/bin/sh
# Copies the needed files, unchanged, from a BearSSL git checkout:
#   git clone https://www.bearssl.org/git/BearSSL
#   sh tools/update_bearssl.sh path/to/BearSSL
# src/bearssl/config.h is ours and is left alone.
set -eu
src=$1
dst=$(dirname "$0")/../src/bearssl
files="aes_ct64 chacha20_ct aes_ct64_ctr aes_ct64_enc ccopy dec32be dec32le dec64be
       ec_all_m31 ec_c25519_m64 ec_p256_m64 ec_prime_i31 ec_secp256r1
       ec_secp384r1 ec_secp521r1 ecdsa_atr ecdsa_i31_bits
       ecdsa_i31_vrfy_asn1 ecdsa_i31_vrfy_raw enc32be enc32le enc64be gcm
       ghash_ctmul64 hmac i31_add i31_bitlen i31_decmod i31_decode
       i31_encode i31_fmont i31_iszero i31_modpow i31_montmul i31_muladd
       i31_ninv31 i31_rshift i31_sub i31_tmont i32_div32 i62_modpow2 mgf1
       multihash rsa_i62_pkcs1_vrfy rsa_i62_pss_vrfy rsa_i62_pub
       rsa_pkcs1_sig_unpad rsa_pss_sig_unpad sha2big sha2small x509_minimal"
for f in $files; do
    cp "$(find "$src/src" -name "$f.c")" "$dst/$f.c"
done
cp "$src"/inc/*.h "$src/src/inner.h" "$dst/"
cp "$src/LICENSE.txt" "$dst/LICENSE.txt"
( cd "$src" && git rev-parse HEAD ) > "$dst/COMMIT"
