// Per-environment require from red/src/plugin/lua/source.rs. Continuations
// replace mlua's synchronous source lookup and protected module evaluation.
#include "internal.h"
#include "name_escapes.h"
#include <stdio.h>

// Red counts all imports still loading in this environment.
enum { MAX_IMPORTS = 32 };
enum { ENV = 1, CACHE, GATE, LOADING, GUARD };
static int request_module(lua_State *L);
static int leave_module(lua_State *L);
static int execute_module(lua_State *L, int status, lua_KContext context);
static int finish_module(lua_State *L, int status, lua_KContext context);
static int module_error(lua_State *L);

void red_install_require(lua_State *L) {
    State *s = red_owner(L);
    lua_pushvalue(L, 2);
    lua_newtable(L);
    lua_pushvalue(L, 3);
    lua_setfield(L, -2, "red");
    lua_newtable(L);
    red_word(L, &s->output, red_root(L, -1, RED_TABLE));
    lua_newtable(L);
    lua_newtable(L);
    lua_pushvalue(L, -2);
    lua_pushcclosure(L, leave_module, 1);
    lua_setfield(L, -2, "__close");
    lua_pushcclosure(L, request_module, GUARD);
    if (!s->has_require) red_unanchor_thread(L);
    s->has_require = true;
    lua_setfield(L, 2, "require");
}

// mlua's Chunk::eval first tries an expression. Feed the prefix separately
// so the host's source doesn't need a second copy on the Lua heap.
typedef struct {
    Input source;
    bool prefix;
} Expression;

static const char *read_expression(lua_State *L, void *data, size_t *n) {
    (void)L;
    Expression *expr = data;
    if (expr->prefix) {
        expr->prefix = false;
        *n = sizeof("return ") - 1;
        return "return ";
    }
    *n = expr->source.length;
    expr->source.length = 0;
    return (const char *)expr->source.bytes;
}

// Stage one compiled function or diagnostic on the protected main stack.
int red_module_reply(lua_State *L, Run *r) {
    Input source = red_bytes(L, &r->input);
    if (r->operation == RED_MODULE_ERROR) {
        red_end(L, &r->input);
        lua_pushlstring(L, (const char *)source.bytes, source.length);
        return 1;
    }
    Input name = red_bytes(L, &r->input);
    red_end(L, &r->input);
    if (memchr(name.bytes, 0, name.length)) red_stop(L, RED_INVALID);
    const char *chunk = lua_pushlstring(L, (const char *)name.bytes, name.length);
    Expression expr = {source, true};
    int status = lua_load(L, read_expression, &expr, chunk, "t");
    if (status == LUA_ERRSYNTAX) {
        lua_pop(L, 1);
        status = luaL_loadbufferx(L, (const char *)source.bytes, source.length, chunk, "t");
    }
    if (status == LUA_ERRMEM)
        lua_pushliteral(L, "memory error: not enough memory");
    else if (status != LUA_OK)
        lua_pushfstring(L, "syntax error: %s", lua_tostring(L, -1));
    return 1;
}

// An odd number of preceding boundaries puts the scalar in an escaped range.
static bool needs_escape(unsigned code) {
    size_t low = 0, high = sizeof(name_escapes) / sizeof(*name_escapes);
    while (low < high) {
        size_t mid = low + (high - low) / 2;
        if (name_escapes[mid] <= code)
            low = mid + 1;
        else
            high = mid;
    }
    return low % 2 != 0;
}

// red_string_argument already validated the full UTF-8 sequence.
static size_t debug_character(luaL_Buffer *b, const char *p) {
    unsigned code = (unsigned char)*p;
    size_t width = 1;
    if (code >= 128) {
        width = code < 0xe0 ? 2 : code < 0xf0 ? 3 : 4;
        code &= 0x7f >> width;
        for (size_t i = 1; i < width; i++)
            code = (code << 6) | (p[i] & 0x3f);
    }
    if (code < ' ' || code == 127 || (code >= 128 && needs_escape(code))) {
        char escaped[16];
        snprintf(escaped, sizeof(escaped), "\\u{%x}", code);
        luaL_addstring(b, escaped);
    } else
        luaL_addlstring(b, p, width);
    return width;
}

// Rust formats module names with Debug, including embedded NUL and quotes.
static int name_error(lua_State *L, const char *before, const char *after) {
    size_t n;
    const char *name = lua_tolstring(L, 1, &n);
    luaL_Buffer b;
    luaL_buffinit(L, &b);
    luaL_addstring(&b, "runtime error: ");
    luaL_addstring(&b, before);
    luaL_addchar(&b, '"');
    for (size_t i = 0; i < n; i++) {
        unsigned char c = name[i];
        switch (c) {
            case '\0': luaL_addstring(&b, "\\0"); break;
            case '\n': luaL_addstring(&b, "\\n"); break;
            case '\r': luaL_addstring(&b, "\\r"); break;
            case '\t': luaL_addstring(&b, "\\t"); break;
            case '"': luaL_addstring(&b, "\\\""); break;
            case '\\': luaL_addstring(&b, "\\\\"); break;
            default:
                i += debug_character(&b, name + i) - 1;
        }
    }
    luaL_addchar(&b, '"');
    luaL_addstring(&b, after);
    luaL_pushresult(&b);
    return red_wrap_error(L);
}

static int request_module(lua_State *L) {
    lua_settop(L, 1);
    red_string_argument(L, 1);
    lua_pushvalue(L, 1);
    if (lua_rawget(L, lua_upvalueindex(CACHE)) != LUA_TNIL) return 1;
    lua_getfield(L, lua_upvalueindex(GATE), "closed");
    if (lua_toboolean(L, -1)) return name_error(L, "require ", " at module load time");
    lua_settop(L, 1);
    State *s = red_owner(L);
    if (L != s->running || !lua_isyieldable(L))
        return name_error(L, "require ", " can't load a module here");

    int depth = 0;
    lua_pushnil(L);
    while (lua_next(L, lua_upvalueindex(LOADING))) {
        if (++depth >= MAX_IMPORTS || lua_rawequal(L, -2, 1))
            return name_error(L, "cyclic or too deep import of ", "");
        lua_pop(L, 1);
    }

    // Slot 2 owns the loading mark across both yields and protected calls.
    // Lua closes it on return, caught error, or abandonment of the thread.
    lua_createtable(L, 1, 0);
    lua_pushvalue(L, 1);
    lua_rawseti(L, 2, 1);
    lua_pushvalue(L, lua_upvalueindex(GUARD));
    lua_setmetatable(L, 2);
    lua_toclose(L, 2);
    lua_pushvalue(L, 1);
    lua_pushboolean(L, 1);
    lua_rawset(L, lua_upvalueindex(LOADING));
    s->requested = true;
    lua_pushvalue(L, 1);
    return lua_yieldk(L, 1, 0, execute_module);
}

static int leave_module(lua_State *L) {
    lua_rawgeti(L, 1, 1);
    lua_pushnil(L);
    lua_rawset(L, lua_upvalueindex(1));
    return 0;
}

static int execute_module(lua_State *L, int status, lua_KContext context) {
    (void)status;
    (void)context;
    if (lua_type(L, 3) == LUA_TSTRING) return red_wrap_error(L);
    if (!lua_isfunction(L, 3)) red_stop(L, RED_INVALID);
    lua_pushvalue(L, lua_upvalueindex(ENV));
    lua_setupvalue(L, 3, 1);
    lua_pushcfunction(L, module_error);
    lua_insert(L, 3);
    status = lua_pcallk(L, 0, 1, 3, 0, finish_module);
    return finish_module(L, status, 0);
}

static int finish_module(lua_State *L, int status, lua_KContext context) {
    (void)context;
    if (status == LUA_ERRMEM) {
        lua_pushliteral(L, "memory error: not enough memory");
        return red_wrap_error(L);
    }
    if (status != LUA_OK && status != LUA_YIELD) {
        if (red_callback_error(L, -1) || red_stop_status(L, -1) != RED_ERROR)
            return lua_error(L);
        return red_wrap_error(L);
    }
    if (lua_isnil(L, -1)) return name_error(L, "module ", " must return a value");
    lua_pushvalue(L, 1);
    lua_pushvalue(L, -2);
    lua_rawset(L, lua_upvalueindex(CACHE));
    return 1;
}

// Capture the traceback before pcall unwinds the module. Lua errors include
// the message handler itself. Callback errors keep the innermost trace.
static int module_error(lua_State *L) {
    if (red_stop_status(L, 1) != RED_ERROR) return 1;
    if (lua_touserdata(L, 1) == &red_budget_error) {
        lua_pushliteral(L, "runtime error: Lua instruction budget exhausted");
    } else if (red_callback_error(L, 1)) {
        if (lua_getiuservalue(L, 1, 2) == LUA_TNIL) {
            luaL_traceback(L, L, NULL, 1);
            lua_setiuservalue(L, 1, 2);
        }
        lua_settop(L, 1);
    } else {
        lua_pushliteral(L, "runtime error: ");
        luaL_tolstring(L, 1, NULL);
        lua_pushliteral(L, "\n");
        luaL_traceback(L, L, NULL, 0);
        lua_concat(L, 4);
    }
    return 1;
}
