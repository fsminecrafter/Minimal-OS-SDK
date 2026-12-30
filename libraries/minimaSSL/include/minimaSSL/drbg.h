#ifndef MINIMASSL_DRBG_H
#define MINIMASSL_DRBG_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * A random number generator for a kernel: a 256-bit key, ChaCha20 for the
 * output and SHA-256 to mix input in. The key is replaced after every
 * request, so somebody who later reads the memory cannot work out numbers
 * that were already given out.
 *
 * It only stretches the randomness it is given: until mssl_drbg_add() has
 * got about 256 bits the outside world cannot guess, output is guessable.
 * All-zero memory is a valid (unseeded) state. Not locked.
 */
typedef struct {
    uint8_t key[32];
} mssl_drbg;

/* Mixes data in. Never makes the state worse, even if the data is known. */
void mssl_drbg_add(mssl_drbg* d, const void* data, size_t len);
/* At most 128 GiB in one request. */
void mssl_drbg_generate(mssl_drbg* d, void* out, size_t len);

#ifdef __cplusplus
}
#endif
#endif
