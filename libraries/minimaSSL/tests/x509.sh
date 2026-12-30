#!/bin/bash
# Makes a small PKI with the host's OpenSSL and checks what MinimaSSL accepts.
# Usage: tests/x509.sh WORKDIR   (CC and CFLAGS are respected)
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
w=$1; mkdir -p "$w"; cd "$w"
q() { "$@" >log.txt 2>&1 || { cat log.txt; exit 1; }; }

key() { # name type
    case $2 in
        rsa*) q openssl genrsa -out $1.key ${2#rsa} ;;
        p*)   q openssl ecparam -name $([ $2 = p256 ] && echo prime256v1 || echo secp384r1) -genkey -noout -out $1.key ;;
    esac
}
# cert name ca|self days subject "extensions" [digest] [start end]
cert() {
    printf '[e]\n%b\n' "$5" > $1.ext
    printf '[ca]\ndefault_ca=d\n[d]\ndatabase=%s.db\nnew_certs_dir=.\nserial=%s.srl\npolicy=p\nunique_subject=no\n[p]\ncommonName=optional\n' $1 $1 > $1.cnf
    : > $1.db; printf '%02X%02X\n' $((RANDOM%100+16)) $((RANDOM%100+16)) > $1.srl
    q openssl req -new -key $1.key -subj "$4" -out $1.csr
    local sign="-cert $2.pem -keyfile $2.key"; [ $2 = self ] && sign="-selfsign -keyfile $1.key"
    q openssl ca -batch -notext -config $1.cnf $sign -in $1.csr -out $1.pem -md ${6:-sha256} \
        -startdate ${7:-20260101000000Z} -enddate ${8:-20360101000000Z} -extfile $1.ext -extensions e
    openssl x509 -in $1.pem -outform DER -out $1.der
}
CA='basicConstraints=critical,CA:TRUE\nkeyUsage=critical,keyCertSign,cRLSign'
leaf() { echo "basicConstraints=critical,CA:FALSE\nkeyUsage=critical,digitalSignature\nextendedKeyUsage=serverAuth\nsubjectAltName=$1"; }

key root rsa2048;  cert root self 0 "/CN=Test Root" "$CA"
key eroot p384;    cert eroot self 0 "/CN=Test EC Root" "$CA" sha384
key evil rsa2048;  cert evil self 0 "/CN=Test Root" "$CA"            # same name, other key
key mid rsa2048;   cert mid root 0 "/CN=Test Mid" "$CA"
key emid p256;     cert emid eroot 0 "/CN=Test EC Mid" "$CA" sha384
key good rsa2048;  cert good mid 0 "/CN=good" "$(leaf 'DNS:good.test,DNS:*.wild.test')"
key ec p256;       cert ec emid 0 "/CN=ec" "$(leaf DNS:ec.test)"
key ec3 p384;      cert ec3 emid 0 "/CN=ec3" "$(leaf DNS:ec3.test)"
cp good.key old.key;   cert old mid 0 "/CN=old" "$(leaf DNS:good.test)" sha256 20260101000000Z 20260201000000Z
cp good.key later.key; cert later mid 0 "/CN=later" "$(leaf DNS:good.test)" sha256 20350101000000Z 20360101000000Z
cp good.key sha1.key;  cert sha1 mid 0 "/CN=sha1" "$(leaf DNS:good.test)" sha1
key weak rsa1024;  cert weak mid 0 "/CN=weak" "$(leaf DNS:good.test)"
cp good.key fake.key;  cert fake evil 0 "/CN=fake" "$(leaf DNS:good.test)"
cp good.key self.key;  cert self self 0 "/CN=good.test" "$(leaf DNS:good.test)"
cp good.key bylf.key;  cert bylf good 0 "/CN=bylf" "$(leaf DNS:good.test)"   # signed by a non-CA
cp good.key cn.key;    cert cn mid 0 "/CN=good.test" "$(leaf DNS:other.test)"
cp good.key nosig.key; cert nosig mid 0 "/CN=x" "basicConstraints=critical,CA:FALSE\nkeyUsage=critical,keyEncipherment\nsubjectAltName=DNS:good.test"
cp good.key crit.key;  cert crit mid 0 "/CN=x" "subjectAltName=DNS:good.test\n1.2.3.4.5=critical,ASN1:NULL"
cp mid.key pl0.key;    cert pl0 root 0 "/CN=Test PL0" 'basicConstraints=critical,CA:TRUE,pathlen:0\nkeyUsage=critical,keyCertSign'
cp mid.key deep.key;   cert deep pl0 0 "/CN=Test Deep" "$CA"
cp good.key dl.key;    cert dl deep 0 "/CN=x" "$(leaf DNS:good.test)"
python3 - <<'P'
b = bytearray(open("good.der", "rb").read()); b[-5] ^= 1; open("badsig.der", "wb").write(b)
b = open("good.der", "rb").read(); i = b.index(b"good.test"); open("edited.der", "wb").write(b[:i] + b"evil.test" + b[i+9:])
open("cut.der", "wb").write(b[:len(b) // 2]); open("extra.der", "wb").write(b + b"\0"); open("empty.der", "wb")
open("hash.bin", "wb").write(bytes(range(32))); open("hash2.bin", "wb").write(bytes(32))
P
{ head -c 64 /dev/zero | tr '\0' ' '; printf 'TLS 1.3, server CertificateVerify\0'; cat hash.bin; } > tosign.bin
{ head -c 64 /dev/zero | tr '\0' ' '; printf 'TLS 1.3, client CertificateVerify\0'; cat hash.bin; } > client.bin
pss() { openssl dgst -sha$2 -sign good.key -sigopt rsa_padding_mode:pss -sigopt rsa_pss_saltlen:${3:--1} -out $1 ${4:-tosign.bin}; }
pss pss256.sig 256; pss pss384.sig 384; pss pss512.sig 512; pss salt0.sig 256 0; pss client.sig 256 -1 client.bin
openssl dgst -sha256 -sign good.key -out pkcs1.sig tosign.bin
openssl dgst -sha256 -sign ec.key -out ec.sig tosign.bin
openssl dgst -sha384 -sign ec3.key -out ec3.sig tosign.bin
openssl dgst -sha256 -sign root.key -sigopt rsa_padding_mode:pss -sigopt rsa_pss_saltlen:-1 -out other.sig tosign.bin

python3 "$root/tools/make_roots.py" root.pem eroot.pem --name test_roots --source test -o test_roots.c 2>/dev/null
${CC:-gcc} ${CFLAGS:--g -O1} -I "$root/include" -I "$root/src" "$root"/src/*.c "$root"/src/bearssl/*.c \
    "$root/tests/x509_check.c" test_roots.c -o x509_check

NOW=1800000000   # 2027-01-15
fails=0; count=0
t() { # expected, then arguments
    local want=$1 got; shift
    got=$(./x509_check "$@" 2>&1) || true
    count=$((count + 1))
    [ "$got" = "$want" ] || { echo "FAIL: x509_check $*"; echo "  wanted '$want', got '$got'"; fails=$((fails + 1)); }
}
OK=ok; UNT="certificate not trusted"; HOST="certificate is for another host"
DATE="certificate expired or not yet valid"; BAD="bad certificate"; SIG="bad signature"
CLOCK="clock not set, cannot check certificate"; NONE="no certificate"
t "$OK"   good.test $NOW good.der mid.der
t "$OK"   good.test $NOW good.der mid.der root.der
t "$OK"   GOOD.Test. $NOW good.der mid.der
t "$OK"   a.wild.test $NOW good.der mid.der
t "$HOST" a.b.wild.test $NOW good.der mid.der
t "$HOST" wild.test $NOW good.der mid.der
t "$HOST" evil.test $NOW good.der mid.der
t "$HOST" good.test.evil.test $NOW good.der mid.der
t "$HOST" good.test $NOW cn.der mid.der
t "$NONE" "" $NOW good.der mid.der
t "$NONE" . $NOW good.der mid.der
t "$NONE" good.test $NOW
t "$OK"   ec.test $NOW ec.der emid.der
t "$OK"   ec3.test $NOW ec3.der emid.der
t "$UNT"  good.test $NOW good.der
t "$UNT"  good.test $NOW self.der
t "$UNT"  good.test $NOW fake.der
t "$UNT"  good.test $NOW fake.der evil.der
t "$UNT"  moz:good.test $NOW good.der mid.der
t "$UNT"  good.test $NOW bylf.der good.der mid.der
t "$UNT"  good.test $NOW dl.der deep.der pl0.der
t "$DATE" good.test $NOW old.der mid.der
t "$DATE" good.test $NOW later.der mid.der
t "$DATE" good.test 2500000000 good.der mid.der
t "$CLOCK" good.test 0 good.der mid.der
t "$CLOCK" good.test 1500000000 good.der mid.der
t "$BAD"  good.test $NOW nosig.der mid.der
t "$BAD"  good.test $NOW crit.der mid.der
t "$BAD"  good.test $NOW sha1.der mid.der
t "certificate key too weak" good.test $NOW weak.der mid.der
t "$SIG"  good.test $NOW badsig.der mid.der
t "$SIG"  evil.test $NOW edited.der mid.der
t "$BAD"  good.test $NOW cut.der mid.der
t "$BAD"  good.test $NOW extra.der mid.der
t "$BAD"  good.test $NOW empty.der mid.der
G="good.test $NOW -v"; C="good.der mid.der"
t "$OK"  $G 0804 hash.bin pss256.sig $C
t "$OK"  $G 0805 hash.bin pss384.sig $C
t "$OK"  $G 0806 hash.bin pss512.sig $C
t "$OK"  ec.test $NOW -v 0403 hash.bin ec.sig ec.der emid.der
t "$OK"  ec3.test $NOW -v 0503 hash.bin ec3.sig ec3.der emid.der
t "$SIG" $G 0804 hash2.bin pss256.sig $C
t "$SIG" $G 0805 hash.bin pss256.sig $C
t "$SIG" $G 0804 hash.bin salt0.sig $C
t "$SIG" $G 0804 hash.bin client.sig $C
t "$SIG" $G 0804 hash.bin other.sig $C
t "$SIG" $G 0804 hash.bin pkcs1.sig $C
t "$SIG" $G 0401 hash.bin pkcs1.sig $C
t "$SIG" $G 0403 hash.bin ec.sig $C
t "$SIG" ec.test $NOW -v 0804 hash.bin pss256.sig ec.der emid.der
t "$SIG" ec.test $NOW -v 0503 hash.bin ec3.sig ec.der emid.der
t "$SIG" ec.test $NOW -v 0403 hash2.bin ec.sig ec.der emid.der
t "$NONE" $G 0804 hash.bin empty.der $C
if [ $fails = 0 ]; then echo "certificates: all $count checks ok"; else echo "$fails of $count FAILED"; exit 1; fi
