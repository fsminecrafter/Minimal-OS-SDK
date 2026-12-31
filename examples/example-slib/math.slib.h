#ifndef MINIMALOS_EXAMPLE_SLIB_MATH_H
#define MINIMALOS_EXAMPLE_SLIB_MATH_H

#include <stdint.h>
#include "slib.h"

#ifdef __cplusplus
extern "C" {
#endif

uint64_t math_slib_add(uint64_t left, uint64_t right);
uint64_t math_slib_increment_counter(void);

/* The library loads when one of these is called for the first time. */
MOS_SLIB_IMPORT(example-slib, math_slib_add);
MOS_SLIB_IMPORT(example-slib, math_slib_increment_counter);

#ifdef __cplusplus
}
#endif

#endif
