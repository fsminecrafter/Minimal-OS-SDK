/*
 * A shared library. Build it, and the program that uses it:
 *
 *     ./build.sh --slib examples/example-slib
 *     ./build.sh examples/use-library.c
 *
 * and put example-slib.slib next to use-library.run, or in
 * 0:/programs/libraries. See docs/libraries.md.
 */
#include "math.slib.h"

static uint64_t counter;

uint64_t math_slib_add(uint64_t left, uint64_t right) {
    return left + right;
}

uint64_t math_slib_increment_counter(void) {
    return ++counter;
}
