// Protected operation state and packet primitives for red/src/plugin/lua.
#ifndef RED_LUA_INTERNAL_H
#define RED_LUA_INTERNAL_H
#include "bridge.h"
#include "vendor/lauxlib.h"
#include "vendor/lualib.h"
#include <limits.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#if __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error The bridge needs a little-endian target
#endif

typedef struct {
    uint8_t *bytes;
    size_t length, capacity;
} Buffer;
typedef struct {
    const uint8_t *bytes;
    size_t length;
} Input;

enum { SUSPENDED = RED_OTHER + 1, MODULE_REQUEST };
typedef struct {
    uint64_t token;
    int kind, next;
} Root;

typedef struct State {
    struct State *next;
    lua_State *lua;
    uint64_t id, memory, used, instructions, spent;
    bool busy, pending, has_require, requested;
    lua_State *running;
    Buffer output, json_input, json_output;
    Root *roots;
    int capacity, available, unpublished;
    const void *array;
} State;

typedef struct {
    State *state;
    uint32_t operation;
    uint64_t target;
    Input input;
    int status;
} Run;

extern char red_array_key, red_roots_key, red_budget_error;
uint64_t red_serial(void);
State *red_owner(lua_State *L);
void *red_resize(void *ptr, size_t length);
bool red_reserve(Buffer *b, size_t n);
_Noreturn void red_stop(lua_State *L, int status);
int red_stop_status(lua_State *L, int index);
void red_put(lua_State *L, Buffer *b, const void *data, size_t n);
void red_byte(lua_State *L, Buffer *b, uint8_t tag);
void red_word(lua_State *L, Buffer *b, uint64_t n);
void red_blob(lua_State *L, Buffer *b, const char *text, size_t n);
int red_tag(lua_State *L, Input *in);
uint64_t red_number(lua_State *L, Input *in);
Input red_bytes(lua_State *L, Input *in);
int red_count(lua_State *L, Input *in);
void red_end(lua_State *L, Input *in);

int red_slot(State *s, uint64_t token);
int red_push_root(lua_State *L, uint64_t token, int kind);
uint64_t red_root(lua_State *L, int index, int kind);
void red_drop(lua_State *L, int index);
void red_unanchor_thread(lua_State *L);
int red_rollback(lua_State *L);

void red_mark_array(lua_State *L);
void red_push_value(lua_State *L, Input *in, bool raw);
void red_raw_value(lua_State *L, Buffer *b, int index);
int red_decode(lua_State *L, Buffer *b, int index);
bool valid_utf8(const char *p, size_t len, char *reason, size_t capacity);
void red_install_require(lua_State *L);
int red_module_reply(lua_State *L, Run *r);
Input red_string_argument(lua_State *L, int index);
bool red_callback_error(lua_State *L, int index);
int red_wrap_error(lua_State *L);
void red_install_data(lua_State *L);
void red_init_callback_errors(lua_State *L);
int red_dispatch(lua_State *L);
int red_format_error(lua_State *L);
#endif
