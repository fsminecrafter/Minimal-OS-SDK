/*
 * MinimaSSL's settings for BearSSL (this file is ours, the rest of the
 * folder is unchanged BearSSL). Portable constant-time C only:
 *  - no SSE/AES-NI: kernel code may not touch the vector registers;
 *  - no system random source or clock: callers pass both explicitly, so a
 *    certificate check without a time fails instead of guessing one.
 */
#ifndef CONFIG_H__
#define CONFIG_H__

#define BR_64               1
#define BR_INT128           1
#define BR_AES_X86NI        0
#define BR_SSE2             0
#define BR_RDRAND           0
#define BR_POWER8           0
#define BR_USE_URANDOM      0
#define BR_USE_GETENTROPY   0
#define BR_USE_WIN32_RAND   0
#define BR_USE_UNIX_TIME    0
#define BR_USE_WIN32_TIME   0

#endif
