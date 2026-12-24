// Packet validation, suspension ownership and stale tokens for red/src/plugin/lua.
#include "check.h"

static uint64_t pause_thread(void) {
    assert(run_script("return coroutine.yield('ask')", RED_START) == RED_OK);
    assert(at(0) && at(8) == 1);
    return at(0);
}

static void rejects(int op, uint64_t target, const Packet *p) {
    if (op == RED_RESUME) target = pause_thread();
    input = *p;
    assert(invoke(op, target) == RED_INVALID && output.length == 0);
    if (op == RED_RESUME) assert(invoke(RED_RELEASE, target) == RED_INVALID);
}

// Every prefix, a trailing byte, and a packet with all tags/lengths invalid.
// A malformed resume consumes the target, so each attempt needs a fresh one.
static void exercise(int op, uint64_t target) {
    Packet valid = input;
    clear();
    Packet bad = valid;
    for (size_t i = 0; i < valid.length; i++) {
        bad.length = i;
        rejects(op, target, &bad);
    }
    bad.length = valid.length + 1;
    bad.bytes[valid.length] = 0;
    rejects(op, target, &bad);
    memset(bad.bytes, 255, bad.length);
    rejects(op, target, &bad);
    input = valid;
    assert(invoke(op, target) == RED_OK);
}

static void key(void) {
    tag_in(1);
    tag_in(RED_STRING);
    string_in("key");
}

static void record(void) {
    tag_in(RED_OBJECT);
    word_in(1);
    string_in("list");
    tag_in(RED_ARRAY);
    word_in(3);
    tag_in(RED_STRING);
    string_in("abc");
    token(RED_FLOAT, 0x3ff8000000000000);
    tag_in(RED_NULL);
}

static void tables(void) {
    exercise(RED_GLOBALS, 0);
    exercise(RED_ENVIRONMENT, 0);
    exercise(RED_CREATE_TABLE, 0);
    uint64_t t = at(0);
    key();
    record();
    exercise(RED_SET, t);
    key();
    exercise(RED_GET, t);
    assert(output.bytes[0] == RED_TABLE);
    exercise(RED_RAW_LEN, t);
    assert(at(0) == 0);
    exercise(RED_PAIRS, t);
    assert(at(0) == 1);
    exercise(RED_MARK_ARRAY, t);
    exercise(RED_INSTALL_DATA, t);
    exercise(RED_RETAIN, t);
    uint64_t copy = at(0);
    exercise(RED_RELEASE, t);
    assert(invoke(RED_RELEASE, t) == RED_INVALID);
    assert(invoke(RED_RAW_LEN, copy) == RED_OK);
    record();
    exercise(RED_TO_LUA, 0);
    token(RED_TABLE, at(1));
    exercise(RED_FROM_LUA, 0);
    assert(output.bytes[0] == RED_OBJECT);
}

static void functions(void) {
    string_in("return ...");
    string_in("@test");
    exercise(RED_LOAD, globals);
    uint64_t f = at(0);
    exercise(RED_INFO, f);
    assert(output.bytes[0] && at(1) == 5);
    exercise(RED_BEGIN_TURN, 0);
    word_in(1);
    token(RED_INT, 42);
    exercise(RED_CALL, f);
    assert(at(0) == 1 && at(9) == 42);
    word_in(1);
    tag_in(RED_NIL);
    exercise(RED_START, f);
    assert(!at(0) && at(8) == 1);
    uint64_t thread = pause_thread();
    assert(invoke(RED_RETAIN, thread) == RED_INVALID);
    token(RED_OTHER, thread);
    assert(invoke(RED_FROM_LUA, 0) == RED_INVALID);
    word_in(1);
    tag_in(RED_TRUE);
    exercise(RED_RESUME, thread);
    assert(!at(0) && at(8) == 1 && output.bytes[16] == RED_TRUE);
    assert(invoke(RED_RELEASE, thread) == RED_INVALID);
    assert(invoke(RED_RAW_LEN, f) == RED_INVALID);
    token(RED_TABLE, f);
    assert(invoke(RED_FROM_LUA, 0) == RED_INVALID);
    token(RED_FUNCTION, f);
    assert(invoke(RED_TO_LUA, 0) == RED_INVALID);
    pause_thread(); // close with outstanding scripts
    pause_thread();
}

static void bad_lengths(void) {
    for (int kind = RED_STRING; kind <= RED_OBJECT; kind++) {
        token(kind, UINT64_MAX);
        assert(invoke(RED_TO_LUA, 0) == RED_INVALID);
    }
    tag_in(RED_OBJECT);
    word_in(1);
    word_in(UINT64_MAX);
    tag_in(RED_TRUE);
    assert(invoke(RED_TO_LUA, 0) == RED_INVALID);
    for (int i = 0; i < 300; i++)
        token(RED_ARRAY, 1);
    tag_in(RED_TRUE);
    assert(invoke(RED_TO_LUA, 0) == RED_INVALID);
    string_in("return");
    word_in(1);
    tag_in(0);
    assert(invoke(RED_LOAD, globals) == RED_INVALID);
    tag_in(2);
    tag_in(RED_NIL);
    assert(invoke(RED_GET, globals) == RED_INVALID);
    uint64_t n;
    assert(red_lua_run(vm, RED_GET, globals, NULL, 1, NULL, 0, &n) == RED_INVALID);
    assert(red_lua_run(vm, RED_GET, globals, input.bytes, SIZE_MAX, NULL, 0, &n) == RED_INVALID);
    assert(red_lua_run(vm, RED_GLOBALS, 0, NULL, 0, NULL, 1, &n) == RED_INVALID);
    assert(red_lua_run(vm, RED_GLOBALS, 0, NULL, 0, NULL, 0, NULL) == RED_INVALID);
}

static void pending_reply(void) {
    uint64_t n;
    assert(red_lua_run(vm, RED_CREATE_TABLE, 0, NULL, 0, NULL, 0, &n) == RED_OK && n == 8);
    assert(invoke(RED_MEMORY_USED, 0) == RED_INVALID);
    assert(red_lua_copy_reply(vm, output.bytes, 7) == RED_INVALID);
    assert(red_lua_copy_reply(vm, NULL, 8) == RED_INVALID);
    assert(red_lua_copy_reply(vm, output.bytes, 8) == RED_OK);
    output.length = 8;
    uint64_t root = at(0);
    assert(red_lua_copy_reply(vm, output.bytes, 8) == RED_INVALID);
    assert(invoke(RED_RELEASE, root) == RED_OK);
    assert(get_root(RED_CREATE_TABLE, 0) != root);
    assert(invoke(RED_RAW_LEN, root) == RED_INVALID);
}

void check_operations(void) {
    exercise(RED_MEMORY_USED, 0);
    assert(at(0) > 0);
    tables();
    functions();
    bad_lengths();
    pending_reply();
    assert(invoke(-1, globals) == RED_INVALID);
    uint64_t other = red_lua_open(RED_PAYLOAD_LIMIT, 500);
    assert(other);
    uint64_t n;
    assert(red_lua_run(other, RED_RELEASE, globals, NULL, 0, NULL, 0, &n) == RED_INVALID);
    token(RED_TABLE, globals);
    assert(red_lua_run(other, RED_FROM_LUA, 0, input.bytes, input.length, NULL, 0, &n) ==
           RED_INVALID);
    clear();
    assert(red_lua_run(other, RED_GLOBALS, 0, NULL, 0, NULL, 0, &n) == RED_OK);
    red_lua_close(other);
}
