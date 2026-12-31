#!/bin/sh
# Builds the SDK's libraries into a folder: libraries/build.sh <folder>
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
OUT=${1:?Usage: $0 <folder>}
mkdir -p "$OUT"
for NAME in image archive json http config; do
    CFLAGS="${CFLAGS:-} -O2" "$HERE/../build.sh" --slib --output "$OUT/$NAME.slib" "$HERE/$NAME"
done
