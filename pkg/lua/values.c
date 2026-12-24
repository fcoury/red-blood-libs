// Raw values and host-to-Lua tables from red/src/plugin/lua/value.rs.
#include "internal.h"

// Incoming packets are untrusted. Leave room for serde_json's 127 containers.
enum { PUSH_DEPTH = 256 };

void red_mark_array(lua_State *L) {
    lua_rawgetp(L, LUA_REGISTRYINDEX, &red_array_key);
    lua_setmetatable(L, -2);
}

static void push(lua_State *L, Input *in, bool raw, int depth);

static void push_string(lua_State *L, Input *in) {
    Input s = red_bytes(L, in);
    lua_pushlstring(L, (const char *)s.bytes, s.length);
}

static void push_table(lua_State *L, Input *in, bool array, int depth) {
    if (depth >= PUSH_DEPTH) red_stop(L, RED_INVALID);
    int n = red_count(L, in);
    if (!array && (size_t)n > in->length / 9) red_stop(L, RED_INVALID);
    if (!lua_checkstack(L, 6)) red_stop(L, RED_MEMORY);
    lua_createtable(L, array ? n : 0, array ? 0 : n);
    for (int i = 1; i <= n; i++) {
        if (!array) push_string(L, in);
        push(L, in, false, depth + 1);
        if (array)
            lua_rawseti(L, -2, i);
        else
            lua_rawset(L, -3);
    }
    if (array) red_mark_array(L);
}

static void push(lua_State *L, Input *in, bool raw, int depth) {
    int kind = red_tag(L, in);
    switch (kind) {
        case RED_NIL:
            lua_pushnil(L);
            break;
        case RED_NULL:
            lua_pushlightuserdata(L, NULL);
            break;
        case RED_FALSE:
        case RED_TRUE:
            lua_pushboolean(L, kind == RED_TRUE);
            break;
        case RED_INT:
            lua_pushinteger(L, (int64_t)red_number(L, in));
            break;
        case RED_FLOAT: {
            uint64_t bits = red_number(L, in);
            double value;
            memcpy(&value, &bits, 8);
            lua_pushnumber(L, value);
            break;
        }
        case RED_STRING:
            push_string(L, in);
            break;
        case RED_ARRAY:
        case RED_OBJECT:
            push_table(L, in, kind == RED_ARRAY, depth);
            break;
        case RED_FUNCTION:
        case RED_TABLE:
        case RED_OTHER:
            if (!raw) red_stop(L, RED_INVALID);
            red_push_root(L, red_number(L, in), kind);
            break;
        default:
            red_stop(L, RED_INVALID);
    }
}

void red_push_value(lua_State *L, Input *in, bool raw) {
    push(L, in, raw, 0);
}

void red_raw_value(lua_State *L, Buffer *b, int index) {
    int type = lua_type(L, index);
    switch (type) {
        case LUA_TNIL:
            return red_byte(L, b, RED_NIL);
        case LUA_TLIGHTUSERDATA:
            if (!lua_touserdata(L, index)) return red_byte(L, b, RED_NULL);
            break;
        case LUA_TBOOLEAN:
            return red_byte(L, b, lua_toboolean(L, index) ? RED_TRUE : RED_FALSE);
        case LUA_TNUMBER: {
            if (lua_isinteger(L, index)) {
                red_byte(L, b, RED_INT);
                return red_word(L, b, lua_tointeger(L, index));
            }
            double n = lua_tonumber(L, index);
            red_byte(L, b, RED_FLOAT);
            return red_put(L, b, &n, 8);
        }
        case LUA_TSTRING: {
            size_t n;
            const char *p = lua_tolstring(L, index, &n);
            red_byte(L, b, RED_STRING);
            return red_blob(L, b, p, n);
        }
    }
    int kind = type == LUA_TFUNCTION ? RED_FUNCTION : type == LUA_TTABLE ? RED_TABLE : RED_OTHER;
    red_byte(L, b, kind);
    red_word(L, b, red_root(L, index, kind));
}
