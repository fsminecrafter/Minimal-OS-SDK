/* Many small pieces of memory: malloc() in a library is a system call each
 * time, so these are cut from larger blocks and used again. */
#ifndef SLIB_COMMON_ALLOC_H
#define SLIB_COMMON_ALLOC_H
#include "os.h"

#if defined(SLIB_HOST) && !defined(SLIB_POOL)       /* lets the tests find mistakes */
#define pool_alloc malloc
#define pool_free free
#define pool_realloc realloc
#else
typedef union pool_piece { union pool_piece* next; size_t size; uint8_t align[16]; } pool_piece;
static pool_piece* pool_lists[33];                  /* by size, in steps of 16 bytes */
static uint8_t* pool_at;
static size_t pool_left;
static int pool_busy;

static void* pool_alloc(size_t size) {
    size_t steps = (size + 15) / 16;
    pool_piece* p;
    if (steps > 32) {
        if (size > (size_t)-1 - 32 || !(p = (pool_piece*)malloc(size + 16))) return NULL;
        p->size = size;
        return p + 1;
    }
    if (!steps) steps = 1;
    while (__atomic_exchange_n(&pool_busy, 1, __ATOMIC_ACQUIRE)) __builtin_ia32_pause();
    if ((p = pool_lists[steps])) pool_lists[steps] = p->next;
    else {
        size_t need = (steps + 1) * 16;
        if (pool_left < need) {
            uint8_t* block = (uint8_t*)malloc(65536);
            if (block) { pool_at = block; pool_left = 65536; }
        }
        if (pool_left >= need) { p = (pool_piece*)pool_at; pool_at += need; pool_left -= need; }
    }
    __atomic_store_n(&pool_busy, 0, __ATOMIC_RELEASE);
    if (!p) return NULL;
    p->size = steps * 16;
    return p + 1;
}
static void pool_free(void* memory) {
    if (!memory) return;
    pool_piece* p = (pool_piece*)memory - 1;
    if (p->size > 512) { free(p); return; }
    size_t steps = p->size / 16;
    while (__atomic_exchange_n(&pool_busy, 1, __ATOMIC_ACQUIRE)) __builtin_ia32_pause();
    p->next = pool_lists[steps];
    pool_lists[steps] = p;
    __atomic_store_n(&pool_busy, 0, __ATOMIC_RELEASE);
}
UNUSED static void* pool_realloc(void* memory, size_t size) {
    size_t had = memory ? ((pool_piece*)memory - 1)->size : 0;
    if (size <= had) return memory;
    void* bigger = pool_alloc(size);
    if (!bigger) return NULL;
    if (had) memcpy(bigger, memory, had);
    pool_free(memory);
    return bigger;
}
#endif

UNUSED static char* pool_text(const char* s, size_t n) {
    char* t = (char*)pool_alloc(n + 1);
    if (t) { if (n) memcpy(t, s, n); t[n] = 0; }
    return t;
}
#endif
