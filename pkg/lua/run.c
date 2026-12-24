// Execution and diagnostics for red/src/plugin/lua/mod.rs and command.rs.
// Stage arguments and results on the protected main stack.
#include "internal.h"

static void text(lua_State *L, Buffer *b, const char *s) {
    red_put(L, b, s, strlen(s));
}

// mlua merges nested callback traces at their common outer frames and
// marks the first frame of the outermost callback with '>'.
static void callback_trace(lua_State *L, Buffer *b, int index, const char *trace, size_t n) {
    if (lua_getiuservalue(L, index, 2) == LUA_TSTRING) {
        size_t length;
        const char *inner = lua_tolstring(L, -1, &length);
        size_t header = sizeof("stack traceback:\n\t") - 1;
        if (n > header && length >= n &&
            !memcmp(inner + length - (n - header), trace + header, n - header)) {
            red_put(L, b, inner, length - (n - header));
            red_byte(L, b, '>');
            trace += header;
            n -= header;
        } else {
            red_put(L, b, inner, length);
            red_byte(L, b, '\n');
        }
    }
    red_put(L, b, trace, n);
    red_byte(L, b, '\n');
}

static void diagnostic(lua_State *L, lua_State *thread, int index) {
    Buffer *b = &red_owner(L)->output;
    b->length = 0;
    if (lua_touserdata(L, index) == &red_budget_error) {
        text(L, b, "runtime error: Lua instruction budget exhausted");
        return;
    }
    bool callback = red_callback_error(L, index);
    if (!callback) text(L, b, "runtime error: ");
    size_t n;
    const char *message = luaL_tolstring(L, index, &n);
    red_put(L, b, message, n);
    red_byte(L, b, '\n');
    luaL_traceback(L, thread, NULL, thread == L ? 1 : 0);
    const char *trace = lua_tolstring(L, -1, &n);
    // The synchronous stack ends in our dispatch trampoline.
    if (thread == L) {
        const char *last = strrchr(trace, '\n');
        if (last) n = last - trace;
    }
    if (callback)
        callback_trace(L, b, index, trace, n);
    else
        red_put(L, b, trace, n);
}

int red_format_error(lua_State *L) {
    if (red_stop_status(L, 1) == RED_ERROR) diagnostic(L, L, 1);
    lua_pushvalue(L, 1);
    return 1;
}

static void load(lua_State *L, Run *r) {
    Input source = red_bytes(L, &r->input), name = red_bytes(L, &r->input);
    red_end(L, &r->input);
    if (memchr(name.bytes, 0, name.length)) red_stop(L, RED_INVALID);
    const char *chunk = lua_pushlstring(L, (const char *)name.bytes, name.length);
    int result = luaL_loadbufferx(L, (const char *)source.bytes, source.length, chunk, "t");
    Buffer *b = &r->state->output;
    if (result == LUA_ERRMEM) red_stop(L, RED_MEMORY);
    if (result != LUA_OK) {
        r->status = RED_ERROR;
        text(L, b, "syntax error: ");
        text(L, b, lua_tostring(L, -1));
        return;
    }
    lua_pushvalue(L, 2);
    lua_setupvalue(L, -2, 1);
    red_word(L, b, red_root(L, -1, RED_FUNCTION));
}

static void info(lua_State *L, Buffer *b) {
    lua_Debug ar;
    lua_getinfo(L, ">S", &ar);
    red_byte(L, b, ar.source != NULL);
    if (ar.source) red_blob(L, b, ar.source, ar.srclen);
    red_byte(L, b, ar.linedefined >= 0);
    if (ar.linedefined >= 0) red_word(L, b, ar.linedefined);
}

static int arguments(lua_State *L, Input *in) {
    int n = red_count(L, in);
    if (!lua_checkstack(L, n + LUA_MINSTACK)) red_stop(L, RED_MEMORY);
    for (int i = 0; i < n; i++)
        red_push_value(L, in, true);
    red_end(L, in);
    return n;
}

static void results(lua_State *L, Buffer *b, int n) {
    if (!lua_checkstack(L, LUA_MINSTACK)) {
        // LUA_MULTRET can fill the entire frame. Make room for the marker.
        lua_settop(L, 1);
        red_stop(L, RED_MEMORY);
    }
    red_word(L, b, n);
    int first = lua_gettop(L) - n + 1;
    for (int i = 0; i < n; i++)
        red_raw_value(L, b, first + i);
}

static void thread_reply(lua_State *L, Run *r, lua_State *thread, int status, int returned);

static void run_thread(lua_State *L, Run *r) {
    bool start = r->operation == RED_START;
    lua_State *thread = start ? lua_newthread(L) : lua_tothread(L, 2);
    State *s = r->state;
    if (start) lua_insert(L, 2);
    // Keep the coroutine reachable across a longjmp in argument or reply
    // conversion. Rollback closes its outstanding module guards.
    if (s->has_require) {
        lua_pushvalue(L, 2);
        lua_rawsetp(L, LUA_REGISTRYINDEX, &s->running);
        s->running = thread;
    }
    if (!start) red_drop(L, red_slot(s, r->target));
    int n = start || r->operation == RED_RESUME ? arguments(L, &r->input) : red_module_reply(L, r);
    if (!lua_checkstack(thread, n + start)) red_stop(L, RED_MEMORY);
    lua_xmove(L, thread, n + start);

    // The thread stays anchored at slot 2 through conversion and traceback.
    int returned;
    s->requested = false;
    int status = lua_resume(thread, L, n, &returned);
    thread_reply(L, r, thread, status, returned);
    if (s->running && r->status == RED_OK) red_unanchor_thread(L);
}

static void thread_reply(lua_State *L, Run *r, lua_State *thread, int status, int returned) {
    if (status == LUA_ERRMEM) red_stop(L, RED_MEMORY);
    if (status != LUA_OK && status != LUA_YIELD) {
        lua_xmove(thread, L, 1);
        int code = red_stop_status(L, -1);
        if (code != RED_ERROR) red_stop(L, code);
        r->status = RED_ERROR;
        diagnostic(L, thread, lua_gettop(L));
        return;
    }
    if (!lua_checkstack(L, returned + LUA_MINSTACK)) red_stop(L, RED_MEMORY);
    lua_xmove(thread, L, returned);
    Buffer *b = &r->state->output;
    if (status == LUA_YIELD && r->state->requested) {
        size_t n;
        const char *name = lua_tolstring(L, -1, &n);
        red_word(L, b, red_root(L, 2, MODULE_REQUEST));
        red_word(L, b, UINT64_MAX);
        red_blob(L, b, name, n);
        return;
    }
    red_word(L, b, status == LUA_YIELD ? red_root(L, 2, SUSPENDED) : 0);
    results(L, b, returned);
}

static void environment(lua_State *L) {
    static const char *names[] = {"assert",   "error",    "ipairs", "pairs",    "next",   "select",
                                  "tonumber", "tostring", "type",   "rawequal", "rawget", "math",
                                  "table",    "string",   "utf8",   "_VERSION"};
    lua_createtable(L, 0, 16);
    for (size_t i = 0; i < sizeof(names) / sizeof(*names); i++) {
        lua_getglobal(L, names[i]);
        lua_setfield(L, -2, names[i]);
    }
}

static int flag(lua_State *L, Input *in) {
    int value = red_tag(L, in);
    if (value > 1) red_stop(L, RED_INVALID);
    return value;
}

static void field(lua_State *L, Run *r) {
    int raw = flag(L, &r->input);
    red_push_value(L, &r->input, true);
    if (r->operation == RED_SET) {
        red_push_value(L, &r->input, true);
        red_end(L, &r->input);
        if (raw)
            lua_rawset(L, 2);
        else
            lua_settable(L, 2);
    } else {
        red_end(L, &r->input);
        if (raw)
            lua_rawget(L, 2);
        else
            lua_gettable(L, 2);
        red_raw_value(L, &r->state->output, -1);
    }
}

static void pairs(lua_State *L, Buffer *b) {
    uint64_t n = 0;
    red_word(L, b, 0);
    lua_pushnil(L);
    while (lua_next(L, 2)) {
        red_raw_value(L, b, -2);
        red_raw_value(L, b, -1);
        n++;
        lua_pop(L, 1);
    }
    memcpy(b->bytes, &n, 8);
}

static void table_operation(lua_State *L, Run *r) {
    red_push_root(L, r->target, RED_TABLE);
    Buffer *b = &r->state->output;
    switch (r->operation) {
        case RED_LOAD:
            return load(L, r);
        case RED_SET:
        case RED_GET:
            return field(L, r);
        case RED_INSTALL_REQUIRE:
            red_push_root(L, red_number(L, &r->input), RED_TABLE);
            red_end(L, &r->input);
            return red_install_require(L);
    }
    red_end(L, &r->input);
    switch (r->operation) {
        case RED_RAW_LEN:
            return red_word(L, b, lua_rawlen(L, 2));
        case RED_PAIRS:
            return pairs(L, b);
        case RED_MARK_ARRAY:
            return red_mark_array(L);
        case RED_INSTALL_DATA:
            return red_install_data(L);
        default:
            red_stop(L, RED_INVALID);
    }
}

static void state_operation(lua_State *L, Run *r) {
    Buffer *b = &r->state->output;
    if (r->operation == RED_TO_LUA || r->operation == RED_FROM_LUA) {
        bool raw = r->operation == RED_FROM_LUA;
        red_push_value(L, &r->input, raw);
        red_end(L, &r->input);
        if (raw)
            r->status = red_decode(L, b, 2);
        else
            red_raw_value(L, b, 2);
        return;
    }
    red_end(L, &r->input);
    switch (r->operation) {
        case RED_MEMORY_USED:
            return red_word(L, b, r->state->used);
        case RED_GLOBALS:
            lua_pushglobaltable(L);
            break;
        case RED_CREATE_TABLE:
            lua_newtable(L);
            break;
        case RED_ENVIRONMENT:
            environment(L);
            break;
        default:
            red_stop(L, RED_INVALID);
    }
    red_word(L, b, red_root(L, 2, RED_TABLE));
}

int red_dispatch(lua_State *L) {
    Run *r = lua_touserdata(L, 1);
    Buffer *b = &r->state->output;
    if (!r->target) {
        state_operation(L, r);
        return 0;
    }
    switch (r->operation) {
        case RED_RELEASE:
        case RED_RETAIN: {
            red_end(L, &r->input);
            int kind = red_push_root(L, r->target, 0);
            if (r->operation == RED_RELEASE) {
                if (kind >= SUSPENDED && r->state->has_require)
                    lua_closethread(lua_tothread(L, 2), L);
                red_drop(L, red_slot(r->state, r->target));
            } else if (kind < SUSPENDED)
                red_word(L, b, red_root(L, 2, kind));
            else
                red_stop(L, RED_INVALID);
            break;
        }
        case RED_INFO:
            red_end(L, &r->input);
            red_push_root(L, r->target, RED_FUNCTION);
            info(L, b);
            break;
        case RED_CALL:
            red_push_root(L, r->target, RED_FUNCTION);
            lua_call(L, arguments(L, &r->input), LUA_MULTRET);
            results(L, b, lua_gettop(L) - 1);
            break;
        case RED_RESUME_MODULE:
        case RED_MODULE_ERROR:
            red_push_root(L, r->target, MODULE_REQUEST);
            run_thread(L, r);
            break;
        case RED_START:
        case RED_RESUME:
            red_push_root(L, r->target, r->operation == RED_START ? RED_FUNCTION : SUSPENDED);
            run_thread(L, r);
            break;
        default:
            table_operation(L, r);
    }
    return 0;
}
