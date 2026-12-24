// Checked wire primitives for the mlua replacement in red/src/plugin/lua.
#include "internal.h"

// A private error identity survives lua_pcall without allocating a string.
static char invalid, exhausted;
_Noreturn void red_stop(lua_State *L, int status) {
    lua_pushlightuserdata(L, status == RED_MEMORY ? &exhausted : &invalid);
    lua_error(L);
    abort();
}

int red_stop_status(lua_State *L, int index) {
    void *p = lua_touserdata(L, index);
    return p == &invalid ? RED_INVALID : p == &exhausted ? RED_MEMORY : RED_ERROR;
}

bool red_reserve(Buffer *b, size_t n) {
    if (n <= b->capacity - b->length) return true;
    if (n > PTRDIFF_MAX - b->length) return false;
    size_t capacity = b->capacity ? b->capacity : 256;
    while (capacity < b->length + n && capacity <= PTRDIFF_MAX / 2)
        capacity *= 2;
    if (capacity < b->length + n) capacity = b->length + n;
    void *p = red_resize(b->bytes, capacity);
    if (!p) return false;
    b->bytes = p;
    b->capacity = capacity;
    return true;
}

void red_put(lua_State *L, Buffer *b, const void *data, size_t n) {
    if (!red_reserve(b, n)) red_stop(L, RED_MEMORY);
    if (n) memcpy(b->bytes + b->length, data, n);
    b->length += n;
}

void red_byte(lua_State *L, Buffer *b, uint8_t value) {
    red_put(L, b, &value, 1);
}
void red_word(lua_State *L, Buffer *b, uint64_t value) {
    red_put(L, b, &value, 8);
}

void red_blob(lua_State *L, Buffer *b, const char *text, size_t n) {
    red_word(L, b, n);
    red_put(L, b, text, n);
}

static const uint8_t *take(lua_State *L, Input *in, size_t n) {
    if (n > in->length) red_stop(L, RED_INVALID);
    const uint8_t *p = in->bytes;
    in->bytes += n;
    in->length -= n;
    return p;
}

int red_tag(lua_State *L, Input *in) {
    return *take(L, in, 1);
}
uint64_t red_number(lua_State *L, Input *in) {
    uint64_t n;
    memcpy(&n, take(L, in, 8), 8);
    return n;
}
Input red_bytes(lua_State *L, Input *in) {
    uint64_t n = red_number(L, in);
    return (Input){take(L, in, n), n};
}
int red_count(lua_State *L, Input *in) {
    uint64_t n = red_number(L, in);
    if (n > in->length || n > INT_MAX - LUA_MINSTACK) red_stop(L, RED_INVALID);
    return (int)n;
}
void red_end(lua_State *L, Input *in) {
    if (in->length) red_stop(L, RED_INVALID);
}
