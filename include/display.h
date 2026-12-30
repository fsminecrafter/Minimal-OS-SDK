#ifndef MINIMALOS_DISPLAY_H
#define MINIMALOS_DISPLAY_H

/* The displays and their resolutions (SYS_DISPLAY, see syscall.h).
 * Every program may read them. Only the program that owns the screen (the
 * window manager) may set one: others get SYS_ERR_PERM. */

#include <stdint.h>
#include "syscall.h"

static inline uint64_t mos_display_call(uint64_t op, uint64_t display,
                                        const void* data, uint64_t extra) {
    uint64_t result;
    register uint64_t r10 __asm__("r10") = extra;
    __asm__ volatile("int $0x80"
                     : "=a"(result), "+r"(r10)
                     : "a"((uint64_t)SYS_DISPLAY), "D"(op), "S"(display),
                       "d"((uint64_t)(uintptr_t)data)
                     : "rcx", "r11", "memory", "cc");
    return result;
}

/* How many displays there are; they are numbered from 0. */
static inline uint32_t mos_display_count(void) {
    uint64_t count = mos_display_call(SYS_DISPLAY_COUNT, 0, 0, 0);
    return count < 64u ? (uint32_t)count : 0u;
}

/* SYS_SUCCESS, or an error (an older kernel, no such display). */
static inline uint64_t mos_display_info(uint32_t display,
                                        syscall_display_info_t* info) {
    info->size = sizeof(*info);
    return mos_display_call(SYS_DISPLAY_INFO, display, info, 0);
}

/* Fills up to `max` modes, the biggest first, and returns how many. */
static inline uint32_t mos_display_modes(uint32_t display,
                                         syscall_display_mode_t* modes,
                                         uint32_t max) {
    uint64_t count = mos_display_call(SYS_DISPLAY_MODES, display, modes, max);
    return count <= max ? (uint32_t)count : 0u;
}

/* 0 x 0 is the screen's own resolution; `flags` are SYS_DISPLAY_SET_*. */
static inline uint64_t mos_display_set(uint32_t display, uint32_t width,
                                       uint32_t height, uint32_t flags) {
    syscall_display_mode_t mode = {width, height, 0, 0};
    return mos_display_call(SYS_DISPLAY_SET, display, &mode, flags);
}

#endif
