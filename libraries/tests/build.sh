#!/bin/sh
# Tests the libraries on a PC: libraries/tests/build.sh [name ...]
# With FUZZ=1 also with damaged files, for a few seconds each.
set -e
cd "$(dirname "$0")/.."
OUT=${OUT:-$(mktemp -d)}
export SDK="$(cd .. && pwd)"
[ $# -gt 0 ] || set -- image archive json http config loader
for NAME; do
    LEAKS=1; [ "$NAME" = config ] && LEAKS=0       # its pool keeps what it has
    ${HOSTCC:-gcc} -std=gnu11 -g -O1 -Wall -Wextra -Wno-unused-parameter -fsanitize=address,undefined -fno-sanitize-recover=undefined \
        -DSLIB_HOST -DMOS_SLIB_SELF="$NAME" -idirafter ../include tests/${NAME}_test.c -lm -o "$OUT/${NAME}_test"
    (cd "$OUT" && ASAN_OPTIONS=detect_leaks=$LEAKS:detect_stack_use_after_return=0 "./${NAME}_test" ${FUZZ:+fuzz})
done
