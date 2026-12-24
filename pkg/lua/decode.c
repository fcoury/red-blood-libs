// Bounded editor data from red/src/plugin/lua/value.rs. Path keys borrow
// anchored Lua strings. Emit the refusal before unwinding the traversal.
#include "internal.h"
#include <math.h>
#include <stdio.h>

// sizeof(husk_runtime::Value) on 64-bit hosts, including its discriminant.
enum { HOST_VALUE_SIZE = 88 };

typedef struct {
    const void *table;
    const char *key;
    size_t length;
} Step;

typedef struct {
    Buffer *out;
    size_t start, remaining;
    Step path[RED_TABLE_DEPTH];
} Walk;

// Rust reports the length of the valid prefix of a broken code point,
// or an incomplete sequence when the input ends in that prefix.
bool valid_utf8(const char *p, size_t len, char *reason, size_t capacity) {
    const unsigned char *s = (const unsigned char *)p;
    for (size_t i = 0; i < len;) {
        unsigned c = s[i];
        if (c < 128) {
            i++;
            continue;
        }
        size_t width = c < 0xe0 ? 2 : c < 0xf0 ? 3 : 4;
        size_t j = 1;
        if (c >= 0xc2 && c <= 0xf4) {
            for (; j < width; j++) {
                if (j == len - i) {
                    snprintf(reason, capacity, "incomplete utf-8 byte sequence from index %zu", i);
                    return false;
                }
                unsigned d = s[i + j];
                if (d < 128 || d > 191) break;
                if (j == 1 && ((c == 0xe0 && d < 160) || (c == 0xed && d >= 160) ||
                               (c == 0xf0 && d < 144) || (c == 0xf4 && d >= 144)))
                    break;
            }
        }
        if (j < width) {
            snprintf(reason, capacity, "invalid utf-8 sequence of %zu bytes from index %zu", j, i);
            return false;
        }
        i += width;
    }
    return true;
}

static bool refuse(lua_State *L, Walk *w, int depth, bool runtime, const char *reason) {
    Buffer *b = w->out;
    b->length = w->start;
    red_word(L, b, depth);
    for (int i = 0; i < depth; i++) {
        Step *s = &w->path[i];
        red_byte(L, b, s->key ? 0 : 1);
        if (s->key)
            red_blob(L, b, s->key, s->length);
        else
            red_word(L, b, s->length);
    }
    red_byte(L, b, runtime);
    red_blob(L, b, reason, strlen(reason));
    return false;
}

static bool charge(lua_State *L, Walk *w, int depth, size_t n) {
    if (n > w->remaining) return refuse(L, w, depth, false, "host payload exceeds 64 MiB");
    w->remaining -= n;
    return true;
}

static bool string(lua_State *L, Walk *w, int depth, const char *s, size_t n) {
    if (!charge(L, w, depth, n)) return false;
    char error[96], reason[160];
    if (!valid_utf8(s, n, error, sizeof(error))) {
        snprintf(reason, sizeof(reason), "error converting Lua string to &str (%s)", error);
        return refuse(L, w, depth, false, reason);
    }
    red_blob(L, w->out, s, n);
    return true;
}

static bool visit(lua_State *L, Walk *w, int depth);

static bool array(lua_State *L, Walk *w, int depth, size_t n) {
    red_byte(L, w->out, RED_ARRAY);
    red_word(L, w->out, n);
    w->path[depth].key = NULL;
    for (size_t i = 1; i <= n; i++) {
        if (lua_rawgeti(L, -1, i) == LUA_TNIL) {
            char reason[64];
            snprintf(reason, sizeof(reason), "array has a hole at %zu", i);
            return refuse(L, w, depth, false, reason);
        }
        w->path[depth].length = i;
        if (!visit(L, w, depth + 1)) return false;
        lua_pop(L, 1);
    }
    lua_pushnil(L);
    while (lua_next(L, -2)) {
        lua_Integer i = lua_tointeger(L, -2);
        if (!lua_isinteger(L, -2) || i < 1 || (uint64_t)i > n)
            return refuse(L, w, depth, true, "expected a dense array");
        lua_pop(L, 1);
    }
    return true;
}

static bool object(lua_State *L, Walk *w, int depth) {
    red_byte(L, w->out, RED_OBJECT);
    size_t at = w->out->length;
    uint64_t n = 0;
    red_word(L, w->out, 0);
    Step *step = &w->path[depth];
    lua_pushnil(L);
    while (lua_next(L, -2)) {
        if (lua_type(L, -2) != LUA_TSTRING)
            return refuse(L, w, depth, false, "record keys must be strings");
        step->key = lua_tolstring(L, -2, &step->length);
        if (!string(L, w, depth, step->key, step->length) || !visit(L, w, depth + 1)) return false;
        lua_pop(L, 1);
        n++;
    }
    memcpy(w->out->bytes + at, &n, 8);
    return true;
}

static bool table(lua_State *L, Walk *w, int depth) {
    const void *ptr = lua_topointer(L, -1);
    for (int i = 0; i < depth; i++)
        if (w->path[i].table == ptr) return refuse(L, w, depth, false, "cyclic table");
    if (depth == RED_TABLE_DEPTH)
        return refuse(L, w, depth, false, "table nesting exceeds 64 levels");
    w->path[depth].table = ptr;
    if (!lua_checkstack(L, 6)) red_stop(L, RED_MEMORY);
    size_t n = lua_rawlen(L, -1);
    bool marked = false;
    if (!n && lua_getmetatable(L, -1)) {
        marked = lua_topointer(L, -1) == red_owner(L)->array;
        lua_pop(L, 1);
    }
    return n || marked ? array(L, w, depth, n) : object(L, w, depth);
}

static bool visit(lua_State *L, Walk *w, int depth) {
    if (!charge(L, w, depth, HOST_VALUE_SIZE)) return false;
    int type = lua_type(L, -1);
    if (type == LUA_TTABLE) return table(L, w, depth);
    if (type == LUA_TSTRING) {
        size_t n;
        const char *s = lua_tolstring(L, -1, &n);
        red_byte(L, w->out, RED_STRING);
        return string(L, w, depth, s, n);
    }
    if (type == LUA_TNIL || (type == LUA_TLIGHTUSERDATA && !lua_touserdata(L, -1))) {
        red_byte(L, w->out, RED_NULL);
        return true;
    }
    if (type == LUA_TBOOLEAN || (type == LUA_TNUMBER && isfinite(lua_tonumber(L, -1)))) {
        red_raw_value(L, w->out, -1);
        return true;
    }
    char reason[80];
    const char *name = type == LUA_TLIGHTUSERDATA ? "lightuserdata" : lua_typename(L, type);
    snprintf(reason, sizeof(reason), "cannot pass %s as editor data", name);
    return refuse(L, w, depth, false, reason);
}

int red_decode(lua_State *L, Buffer *b, int index) {
    Walk w;
    w.out = b;
    w.start = b->length;
    w.remaining = RED_PAYLOAD_LIMIT;
    int top = lua_gettop(L);
    lua_pushvalue(L, index);
    bool ok = visit(L, &w, 0);
    lua_settop(L, top);
    return ok ? RED_OK : RED_REFUSED;
}
