#!/bin/bash
# tests/fuzz.sh [SECONDS] [WORKDIR]: run after test.sh, needs clang.
set -euo pipefail
cd "$(dirname "$0")/.."
secs=${1:-60}; out=${2:-build-test}; mkdir -p "$out/corpus"
python3 - "$out" <<'P'
import sys, glob
o = sys.argv[1]
rd = lambda n: open("%s/pki/%s" % (o, n), "rb").read()
def put(name, *parts):
    open("%s/corpus/%s" % (o, name), "wb").write(b"".join(len(p).to_bytes(2, "big") + p for p in parts))
for s, a, b in (("pss256.sig", "good", "mid"), ("ec.sig", "ec", "emid"), ("ec3.sig", "ec3", "emid"),
                ("pss384.sig", "dl", "deep"), ("salt0.sig", "crit", "mid"), ("ec.sig", "old", "mid")):
    put(a, rd(s), rd(a + ".der"), rd(b + ".der"))
P
# -fno-sanitize=function: BearSSL calls its hash classes through a base type.
clang -g -O1 -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=undefined -fno-sanitize=function -I include -I src \
    src/*.c src/bearssl/*.c "$out/pki/test_roots.c" tests/fuzz_x509.c -o "$out/fuzz_x509"
"$out/fuzz_x509" -max_total_time="$secs" -max_len=6000 -timeout=10 -jobs=${JOBS:-2} -workers=${JOBS:-2} \
    -artifact_prefix="$out/" "$out/corpus" > "$out/fuzz.txt" 2>&1 || { for f in fuzz-*.log; do tail -n 40 "$f"; done; exit 1; }
for f in fuzz-*.log; do tail -n 2 "$f"; done; rm -f fuzz-*.log
