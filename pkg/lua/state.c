// VM lifetime, allocator and jump boundary for red/src/plugin/lua/mod.rs.
#include "internal.h"

static _Thread_local State *states;
char red_budget_error, red_array_key;

State *red_owner(lua_State *L) {
    return *(State **)lua_getextraspace(L);
}

static State *find(uint64_t id) {
    for (State *s = states; s; s = s->next)
        if (s->id == id && !s->busy) return s;
    return NULL;
}

#ifndef RED_TEST_ALLOCATOR
void *red_resize(void *ptr, size_t n) {
    if (n) return realloc(ptr, n);
    free(ptr);
    return NULL;
}
#endif

static void *allocate(void *context, void *ptr, size_t old, size_t n) {
    State *s = context;
    // On a fresh allocation Lua passes a type tag in place of the old size.
    if (!ptr) old = 0;
    uint64_t rest = s->used - old;
    if (n > old && s->memory && (rest > s->memory || n > s->memory - rest)) return NULL;
    void *p = red_resize(ptr, n);
    if (p || !n) s->used = rest + n;
    return p;
}

static void hook(lua_State *L, lua_Debug *event) {
    (void)event;
    State *s = red_owner(L);
    uint64_t before = s->spent;
    s->spent += RED_HOOK_INTERVAL;
    if (before >= s->instructions) {
        lua_pushlightuserdata(L, &red_budget_error);
        lua_error(L);
    }
}

static int setup(lua_State *L) {
    static const luaL_Reg libraries[] = {
        {"_G", luaopen_base},   {"table", luaopen_table}, {"string", luaopen_string},
        {"math", luaopen_math}, {"utf8", luaopen_utf8},   {"coroutine", luaopen_coroutine}};
    for (size_t i = 0; i < sizeof(libraries) / sizeof(*libraries); i++) {
        luaL_requiref(L, libraries[i].name, libraries[i].func, 1);
        lua_pop(L, 1);
    }
    lua_newtable(L);
    lua_rawsetp(L, LUA_REGISTRYINDEX, &red_roots_key);
    lua_newtable(L);
    red_owner(L)->array = lua_topointer(L, -1);
    lua_pushboolean(L, 0);
    lua_setfield(L, -2, "__metatable");
    lua_rawsetp(L, LUA_REGISTRYINDEX, &red_array_key);
    red_init_callback_errors(L);
    lua_sethook(L, hook, LUA_MASKCOUNT, RED_HOOK_INTERVAL);
    return 0;
}

static void destroy(State *s) {
    if (s->lua) lua_close(s->lua);
    red_resize(s->roots, 0);
    red_resize(s->output.bytes, 0);
    red_resize(s->json_input.bytes, 0);
    red_resize(s->json_output.bytes, 0);
    red_resize(s, 0);
}

uint64_t red_lua_open(uint64_t memory, uint64_t instructions) {
    State *s = red_resize(NULL, sizeof(*s));
    if (!s) return 0;
    *s = (State){.instructions = instructions};
    lua_State *L = lua_newstate(allocate, s, luaL_makeseed(NULL));
    s->lua = L;
    if (!L || !lua_checkstack(L, 3)) {
        destroy(s);
        return 0;
    }
    *(State **)lua_getextraspace(L) = s;
    lua_pushcfunction(L, setup);
    if (lua_pcall(L, 0, 0, 0) != LUA_OK) {
        destroy(s);
        return 0;
    }
    s->memory = memory;
    s->id = red_serial();
    s->next = states;
    states = s;
    return s->id;
}

void red_lua_close(uint64_t id) {
    State **link = &states;
    while (*link && (*link)->id != id)
        link = &(*link)->next;
    State *s = *link;
    if (!s || s->busy) abort();
    *link = s->next;
    destroy(s);
}

// This frame owns the reply and the list of provisional roots across longjmp.
// Only the handler, trampoline and its error object occupy the outer stack.
static int execute(Run *run) {
    State *s = run->state;
    lua_State *L = s->lua;
    if (!lua_checkstack(L, 3)) return RED_MEMORY;
    lua_pushcfunction(L, red_format_error);
    lua_pushcfunction(L, red_dispatch);
    lua_pushlightuserdata(L, run);
    int result = lua_pcall(L, 1, 0, 1);
    int status = run->status;
    if (result != LUA_OK) {
        status = result == LUA_ERRRUN ? red_stop_status(L, -1) : RED_MEMORY;
        if (status != RED_ERROR) s->output.length = 0;
    }
    lua_settop(L, 0);
    if (status != RED_OK && (s->unpublished || s->running)) {
        lua_pushcfunction(L, red_rollback);
        if (lua_pcall(L, 0, 0, 0) != LUA_OK) abort();
    }
    s->unpublished = 0;
    return status;
}

int32_t red_lua_run(uint64_t id, uint32_t op, uint64_t target, const uint8_t *input, size_t n,
                    uint8_t *out, size_t capacity, uint64_t *length) {
    if (!length) return RED_INVALID;
    *length = 0;
    State *s = find(id);
    if (!s || s->pending || (!input && n) || (!out && capacity) || n > PTRDIFF_MAX ||
        capacity > PTRDIFF_MAX)
        return RED_INVALID;
    if (op == RED_BEGIN_TURN && !target && !n) {
        s->spent = 0;
        return RED_OK;
    }
    Run run = {s, op, target, {input, n}, RED_OK};
    s->busy = true;
    s->output.length = 0;
    int status = execute(&run);
    s->busy = false;
    *length = s->output.length;
    if (*length > capacity)
        s->pending = true;
    else if (*length)
        memcpy(out, s->output.bytes, *length);
    return status;
}

int32_t red_lua_copy_reply(uint64_t id, uint8_t *out, size_t capacity) {
    State *s = find(id);
    if (!s || !s->pending || !out || capacity < s->output.length || capacity > PTRDIFF_MAX)
        return RED_INVALID;
    memcpy(out, s->output.bytes, s->output.length);
    s->pending = false;
    return RED_OK;
}
