// Sanitizer harness for red/src/plugin/lua, using the public C ABI only.
#include "check.h"
#include <unistd.h>

Packet input, output;
uint64_t vm, globals;

void clear(void) {
    input.length = 0;
}
static void append(const void *bytes, size_t n) {
    assert(n <= PACKET_SIZE - input.length);
    memcpy(input.bytes + input.length, bytes, n);
    input.length += n;
}
void tag_in(uint8_t tag) {
    append(&tag, 1);
}
void word_in(uint64_t n) {
    append(&n, 8);
}
void string_in(const char *text) {
    word_in(strlen(text));
    append(text, strlen(text));
}
void token(int kind, uint64_t id) {
    tag_in(kind);
    word_in(id);
}

uint64_t at(size_t offset) {
    uint64_t n;
    assert(offset <= output.length && output.length - offset >= 8);
    memcpy(&n, output.bytes + offset, 8);
    return n;
}

int invoke(int op, uint64_t target) {
    uint64_t n = 0;
    int status =
        red_lua_run(vm, op, target, input.bytes, input.length, output.bytes, PACKET_SIZE, &n);
    assert(n <= PACKET_SIZE);
    output.length = n;
    clear();
    return status;
}

uint64_t get_root(int op, uint64_t target) {
    assert(invoke(op, target) == RED_OK && output.length == 8 && at(0));
    return at(0);
}

uint64_t load(const char *script) {
    string_in(script);
    string_in("@check.lua");
    return get_root(RED_LOAD, globals);
}

int run_script(const char *script, int op) {
    uint64_t function = load(script);
    word_in(0);
    return invoke(op, function);
}

void open_vm(void) {
    vm = red_lua_open(RED_PAYLOAD_LIMIT, 2000000);
    assert(vm);
    globals = get_root(RED_GLOBALS, 0);
    assert(invoke(RED_INSTALL_DATA, globals) == RED_OK);
}

void close_vm(void) {
    red_lua_close(vm);
    assert(invoke(RED_GLOBALS, 0) == RED_INVALID);
}

int main(void) {
    alarm(20);
    open_vm();
    check_operations();
    check_errors();
    close_vm();
    check_allocations();
    puts("Lua memory check passed");
}
