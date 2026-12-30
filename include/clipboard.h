#ifndef MINIMALOS_CLIPBOARD_H
#define MINIMALOS_CLIPBOARD_H

/* The clipboard: one text that every program copies to and pastes from
 * (SYS_CLIPBOARD, see syscall.h). easyui's text inputs use it by themselves. */

#include <stdint.h>
#include <stddef.h>
#include "syscall.h"
#include "stdlib.h"
#include "string.h"

static inline uint64_t mos_clipboard_call(uint64_t op, const void* text,
                                          uint64_t length) {
    uint64_t result;
    __asm__ volatile("int $0x80"
                     : "=a"(result)
                     : "a"((uint64_t)SYS_CLIPBOARD), "D"(op),
                       "S"((uint64_t)(uintptr_t)text), "d"(length)
                     : "rcx", "r11", "memory", "cc");
    return result;
}

/* Copies `length` bytes of text (at most SYS_CLIPBOARD_MAX). 1 when done;
 * 0 leaves what was there. */
static inline int mos_clipboard_set_n(const char* text, size_t length) {
    return mos_clipboard_call(SYS_CLIPBOARD_SET, text, length) == SYS_SUCCESS;
}
static inline int mos_clipboard_set(const char* text) {
    return mos_clipboard_set_n(text, strlen(text));
}

/* Its length in bytes, 0 when it is empty (or on an older kernel). */
static inline size_t mos_clipboard_length(void) {
    uint64_t length = mos_clipboard_call(SYS_CLIPBOARD_GET, 0, 0);
    return length <= SYS_CLIPBOARD_MAX ? (size_t)length : 0;
}

/* The text with a 0 at its end: free() it. NULL when there is none. */
static inline char* mos_clipboard_get(size_t* length_out) {
    if (length_out) *length_out = 0;
    size_t length = mos_clipboard_length();
    if (!length) return NULL;
    char* text = (char*)malloc(length + 1u);
    if (!text) return NULL;
    uint64_t now = mos_clipboard_call(SYS_CLIPBOARD_GET, text, length);
    if (now > SYS_CLIPBOARD_MAX || !now) {
        free(text);
        return NULL;
    }
    if (now < length) length = (size_t)now;  /* it changed in between */
    text[length] = '\0';
    if (length_out) *length_out = length;
    return text;
}

#endif
