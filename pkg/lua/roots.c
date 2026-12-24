// Registry ownership for red/src/plugin/lua. Slots recycle, serials never do.
#include "internal.h"
#include <stdatomic.h>

char red_roots_key;
// Reserve the low bits for direct indexing. Zero is never a live slot.
enum { SLOT_BITS = 24, SLOT_LIMIT = 1 << SLOT_BITS };

uint64_t red_serial(void) {
    static _Atomic uint64_t next = 1;
    uint64_t n = atomic_fetch_add_explicit(&next, 1, memory_order_relaxed);
    if (n > UINT64_MAX >> SLOT_BITS) abort();
    return n << SLOT_BITS;
}

int red_slot(State *s, uint64_t token) {
    int i = token & (SLOT_LIMIT - 1);
    return i && i < s->capacity && s->roots[i].token == token ? i : 0;
}

int red_push_root(lua_State *L, uint64_t token, int kind) {
    State *s = red_owner(L);
    int i = red_slot(s, token);
    if (!i || (kind && kind != s->roots[i].kind)) red_stop(L, RED_INVALID);
    lua_rawgetp(L, LUA_REGISTRYINDEX, &red_roots_key);
    lua_rawgeti(L, -1, i);
    lua_remove(L, -2);
    return s->roots[i].kind;
}

static void grow(lua_State *L, State *s) {
    if (s->capacity == SLOT_LIMIT) red_stop(L, RED_MEMORY);
    int size = s->capacity ? 2 * s->capacity : 16;
    Root *p = red_resize(s->roots, size * sizeof(Root));
    if (!p) red_stop(L, RED_MEMORY);
    s->roots = p;
    s->available = s->capacity ? s->capacity : 1;
    for (int i = s->available; i < size; ++i)
        p[i] = (Root){.next = i + 1 < size ? i + 1 : 0};
    s->capacity = size;
}

uint64_t red_root(lua_State *L, int index, int kind) {
    State *s = red_owner(L);
    if (!s->available) grow(L, s);
    int i = s->available;
    index = lua_absindex(L, index);
    lua_rawgetp(L, LUA_REGISTRYINDEX, &red_roots_key);
    lua_pushvalue(L, index);
    lua_rawseti(L, -2, i);
    lua_pop(L, 1);

    // Only publish after the last allocating Lua operation.
    s->available = s->roots[i].next;
    s->roots[i] = (Root){red_serial() | i, kind, s->unpublished};
    s->unpublished = i;
    return s->roots[i].token;
}

void red_drop(lua_State *L, int i) {
    State *s = red_owner(L);
    lua_rawgetp(L, LUA_REGISTRYINDEX, &red_roots_key);
    // Replacing an occupied slot never needs a new hash node.
    lua_pushboolean(L, 0);
    lua_rawseti(L, -2, i);
    lua_pop(L, 1);
    s->roots[i] = (Root){.next = s->available};
    s->available = i;
}

// Keep the registry slot occupied so later resumes need no allocation.
void red_unanchor_thread(lua_State *L) {
    State *s = red_owner(L);
    lua_pushboolean(L, 0);
    lua_rawsetp(L, LUA_REGISTRYINDEX, &s->running);
    s->running = NULL;
}

int red_rollback(lua_State *L) {
    State *s = red_owner(L);
    if (s->running) {
        lua_closethread(s->running, L);
        red_unanchor_thread(L);
    }
    while (s->unpublished) {
        int i = s->unpublished;
        s->unpublished = s->roots[i].next;
        red_drop(L, i);
    }
    return 0;
}
