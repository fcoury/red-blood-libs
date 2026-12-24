// Shared helpers for the tree-sitter binding in reference/lib.rs.
#ifndef LP_INTERNAL_H
#define LP_INTERNAL_H
#include "langpack.h"
#include "alloc.h"
#include <string.h>
#include <time.h>

static inline uint64_t copy_text(const char *s, size_t len, uint8_t *out, size_t cap) {
    if (len && len <= cap) memcpy(out, s, len);
    return len;
}

#ifdef LP_CHECK
uint64_t now_micros(void);
#else
static inline uint64_t now_micros(void) {
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t)) abort();
    return (uint64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}
#endif

static inline uint64_t deadline(uint64_t budget) {
    uint64_t now = now_micros();
    return budget > UINT64_MAX - now ? UINT64_MAX : now + budget;
}

void lp_detach_input(TSParser *parser);
void lp_store_node(TSNode node, lp_node *out);
TSNode lp_restore_node(lp_handle tree, const lp_node *node);
#endif
