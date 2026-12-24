// Callback failures, alias expansion and Lua unwinding in red/src/plugin/lua.
#include "check.h"

static uint64_t expired;

int32_t red_lua_json(uint64_t sink, uint32_t op, const uint8_t *p, size_t n) {
    uint64_t length;
    assert(red_lua_run(vm, RED_MEMORY_USED, 0, NULL, 0, NULL, 0, &length) == RED_INVALID);
    assert(red_lua_respond(expired, RED_JSON_TEXT, p, n) == RED_INVALID);
    expired = sink;
    assert(red_lua_respond(sink, 99, p, n) == RED_INVALID);
    assert(red_lua_respond(sink, RED_EXTERNAL_ERROR + 1, p, n) == RED_INVALID);
    assert(red_lua_respond(sink, RED_EXTERNAL_ERROR, NULL, 1) == RED_INVALID);
    assert(red_lua_respond(sink, RED_EXTERNAL_ERROR, p, SIZE_MAX) == RED_INVALID);
    int status;
    if (op == RED_DECODE) {
        assert(red_lua_respond(sink, RED_JSON_TEXT, p, n) == RED_INVALID);
        const uint8_t data[] = {RED_ARRAY, 1, 0, 0, 0, 0, 0, 0, 0, RED_TRUE};
        if (n == 1 && *p == '!') return red_lua_respond(sink, RED_JSON_DATA, data, 2);
        status = red_lua_respond(sink, RED_JSON_DATA, data, sizeof(data));
    } else {
        assert(op == RED_ENCODE);
        assert(n > 0);
        assert(red_lua_respond(sink, RED_JSON_DATA, p, n) == RED_INVALID);
        status = red_lua_respond(sink, *p == RED_OK ? RED_JSON_TEXT : RED_EXTERNAL_ERROR, p, n);
    }
    if (status == RED_OK) assert(red_lua_respond(sink, RED_EXTERNAL_ERROR, p, n) == RED_INVALID);
    return status;
}

static void check_walk(const char *script, const char *reason) {
    assert(run_script(script, RED_CALL) == RED_OK);
    uint64_t t = at(9);
    token(RED_TABLE, t);
    if (reason) {
        assert(invoke(RED_FROM_LUA, 0) == RED_REFUSED);
        size_t n = strlen(reason);
        assert(n <= output.length && memcmp(output.bytes + output.length - n, reason, n) == 0);
    } else
        assert(invoke(RED_FROM_LUA, 0) == RED_OK);
    assert(invoke(RED_RELEASE, t) == RED_OK);
}

static void metamethods(void) {
    const char *script = "local function bad() error('bad') end; "
                         "t=setmetatable({}, {__index=bad,__newindex=bad,__pairs=bad,"
                         "__close=bad,__tostring=bad,__gc=bad}); return t";
    assert(run_script(script, RED_CALL) == RED_OK);
    uint64_t table = at(9);
    tag_in(0);
    tag_in(RED_TRUE);
    assert(invoke(RED_GET, table) == RED_ERROR);
    tag_in(0);
    tag_in(RED_TRUE);
    tag_in(RED_TRUE);
    assert(invoke(RED_SET, table) == RED_ERROR);
    assert(invoke(RED_PAIRS, table) == RED_OK && at(0) == 0);
    assert(run_script("pairs(t)", RED_CALL) == RED_ERROR);
    assert(run_script("local a <close> = t", RED_START) == RED_ERROR);
    assert(run_script("local a <close> = t; error('unwind')", RED_CALL) == RED_ERROR);
    assert(run_script("error(t)", RED_START) == RED_ERROR);
    assert(run_script("error(t)", RED_CALL) == RED_ERROR);
    assert(run_script("setmetatable({}, {__gc=function() error('gc') end}); collectgarbage()",
                      RED_CALL) == RED_OK);
    assert(run_script(
               "at_exit=setmetatable({}, {__gc=function() json.decode('[]'); error('close') end})",
               RED_CALL) == RED_OK);
    assert(run_script("local a <close> = t; coroutine.yield()", RED_START) == RED_OK);
}

void check_errors(void) {
    metamethods();
    check_walk("local t={}; t[1]=t; return t", "cyclic table");
    check_walk("local t={}; for i=1,63 do t={t} end; return t", NULL);
    check_walk("local t={}; for i=1,64 do t={t} end; return t", "table nesting exceeds 64 levels");
    check_walk("local t={}; for i=1,20 do t={t,t} end; return t", "host payload exceeds 64 MiB");
    check_walk("local t={1}; for i=1,7 do t={t,t} end; return t", NULL);
    check_walk("return {1,key=true}", "expected a dense array");
    assert(run_script("return json.decode('!')", RED_START) == RED_INVALID);
    assert(run_script("return json.encode({print})", RED_START) == RED_ERROR);
    assert(run_script("return json.encode(json.decode('[]'))", RED_CALL) == RED_OK);
    assert(red_lua_respond(expired, RED_JSON_TEXT, NULL, 0) == RED_INVALID);
}
