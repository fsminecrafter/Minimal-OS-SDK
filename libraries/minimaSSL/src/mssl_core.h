#ifndef MSSL_CORE_H
#define MSSL_CORE_H

#include <stddef.h>

/* Zeroization the optimizer is not allowed to elide. */
void mssl_cleanse(void* p, size_t n);

#endif
