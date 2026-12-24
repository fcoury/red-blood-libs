// Synchronous red.array and red.json callbacks from red/src/plugin/lua/mod.rs.
#include "internal.h"

typedef struct {
    Buffer input, output;
    uint64_t token;
    int operation, response;
} Sink;

// Blood links C even into tests with no reachable State.open export.
__attribute__((weak)) int32_t red_lua_json(uint64_t sink, uint32_t operation, const uint8_t *input,
                                           size_t length) {
    (void)sink;
    (void)operation;
    (void)input;
    (void)length;
    return RED_INVALID;
}
static _Thread_local Sink *active;
static char red_callback_key;

int32_t red_lua_respond(uint64_t token, uint32_t kind, const uint8_t *data, size_t n) {
    Sink *s = active;
    if (!s || s->token != token || s->response != -1 || (!data && n) || kind > RED_EXTERNAL_ERROR ||
        n > PTRDIFF_MAX)
        return RED_INVALID;
    if (kind <= RED_JSON_DATA && (kind == RED_JSON_DATA) != (s->operation == RED_DECODE))
        return RED_INVALID;
    if (!red_reserve(&s->output, n)) return RED_MEMORY;
    if (n) memcpy(s->output.bytes, data, n);
    s->output.length = n;
    s->response = kind;
    return RED_OK;
}

static int error_text(lua_State *L) {
    lua_getiuservalue(L, 1, 1);
    return 1;
}

void red_init_callback_errors(lua_State *L) {
    lua_newtable(L);
    lua_pushcfunction(L, error_text);
    lua_setfield(L, -2, "__tostring");
    lua_pushboolean(L, 0);
    lua_setfield(L, -2, "__metatable");
    lua_rawsetp(L, LUA_REGISTRYINDEX, &red_callback_key);
}

bool red_callback_error(lua_State *L, int index) {
    if (!lua_getmetatable(L, index)) return false;
    lua_rawgetp(L, LUA_REGISTRYINDEX, &red_callback_key);
    bool matched = lua_rawequal(L, -1, -2);
    lua_pop(L, 2);
    return matched;
}

// A tagged error retains its identity through pcall and rethrow.
// Slot 1 holds the message. Slot 2 can preserve a nested module's trace.
int red_wrap_error(lua_State *L) {
    lua_newuserdatauv(L, 0, 2);
    lua_rawgetp(L, LUA_REGISTRYINDEX, &red_callback_key);
    lua_setmetatable(L, -2);
    lua_pushvalue(L, -2);
    lua_setiuservalue(L, -2, 1);
    return lua_error(L);
}

static int array(lua_State *L) {
    lua_settop(L, 1);
    if (lua_isnil(L, 1))
        lua_newtable(L);
    else if (!lua_istable(L, 1)) {
        lua_pushfstring(L, "bad argument #1: error converting Lua %s to table",
                        luaL_typename(L, 1));
        return red_wrap_error(L);
    }
    red_mark_array(L);
    return 1;
}

static Input json_input(lua_State *L, Sink *s) {
    if (s->operation == RED_ENCODE) {
        red_byte(L, &s->input, 0);
        int status = red_decode(L, &s->input, 2);
        s->input.bytes[0] = status;
        return (Input){s->input.bytes, s->input.length};
    }
    return red_string_argument(L, 2);
}

Input red_string_argument(lua_State *L, int index) {
    size_t n;
    const char *p = lua_tolstring(L, index, &n);
    char reason[96];
    if (!p) {
        lua_pushfstring(
            L, "bad argument #1: error converting Lua %s to String (expected string or number)",
            luaL_typename(L, index));
        red_wrap_error(L);
    } else if (!valid_utf8(p, n, reason, sizeof(reason))) {
        lua_pushfstring(L, "bad argument #1: error converting Lua string to String (%s)", reason);
        red_wrap_error(L);
    }
    return (Input){(const uint8_t *)p, n};
}

static int exchange(lua_State *L) {
    Sink *s = lua_touserdata(L, 1);
    Input input = json_input(L, s);
    Sink *previous = active;
    active = s;
    int status = red_lua_json(s->token, s->operation, input.bytes, input.length);
    active = previous;
    if (status != RED_OK || s->response < 0) red_stop(L, status);

    Input reply = {s->output.bytes, s->output.length};
    if (s->response == RED_JSON_DATA) {
        red_push_value(L, &reply, false);
        red_end(L, &reply);
    } else {
        lua_pushlstring(L, (const char *)reply.bytes, reply.length);
        if (s->response == RED_EXTERNAL_ERROR) return red_wrap_error(L);
    }
    return 1;
}

static int json(lua_State *L) {
    State *state = red_owner(L);
    int op = lua_tointeger(L, lua_upvalueindex(1));
    lua_settop(L, 1);
    Sink s = {state->json_input, state->json_output, red_serial(), op, -1};
    s.input.length = s.output.length = 0;
    state->json_input = state->json_output = (Buffer){0};

    // Both buffers belong to this frame until pcall returns, even if pushing
    // the response fails or a finalizer invokes another JSON callback.
    lua_pushcfunction(L, exchange);
    lua_pushlightuserdata(L, &s);
    lua_pushvalue(L, 1);
    int result = lua_pcall(L, 2, 1, 0);
    red_resize(state->json_input.bytes, 0);
    red_resize(state->json_output.bytes, 0);
    state->json_input = s.input;
    state->json_output = s.output;
    if (result == LUA_ERRMEM) red_stop(L, RED_MEMORY);
    if (result != LUA_OK) return lua_error(L);
    return 1;
}

void red_install_data(lua_State *L) {
    lua_pushcfunction(L, array);
    lua_setfield(L, 2, "array");
    lua_createtable(L, 0, 3);
    lua_pushlightuserdata(L, NULL);
    lua_setfield(L, -2, "null");
    lua_pushinteger(L, RED_ENCODE);
    lua_pushcclosure(L, json, 1);
    lua_setfield(L, -2, "encode");
    lua_pushinteger(L, RED_DECODE);
    lua_pushcclosure(L, json, 1);
    lua_setfield(L, -2, "decode");
    lua_setfield(L, 2, "json");
}
