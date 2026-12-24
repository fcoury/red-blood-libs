// Protected Lua 5.5 operations replacing mlua in red/src/plugin/lua.
// No Lua pointer, registry index or borrowed Lua string crosses this ABI.
#ifndef RED_LUA_BRIDGE_H
#define RED_LUA_BRIDGE_H

#include <stddef.h>
#include <stdint.h>

// State, root and callback IDs are nonzero, process-unique serials. Never
// recycle or wrap them. Look up the state on the owning thread, then each
// root in that state's live roots. Check kind as well as liveness, including
// tokens inside arguments. Reusing a registry slot cannot revive an old ID.
// Reject reentry into a running state. Only respond is callable from Blood
// during a callback. Suspensions have a separate kind from Lua thread values.

// All potentially throwing Lua work, including setup, ref/unref, conversions,
// argument pushes and traceback construction, belongs in a C trampoline under
// lua_pcall on the *same* Lua stack, or inside lua_resume or lua_closethread. Outside protection,
// check stack space and push only a zero-upvalue C function and light userdata
// to enter the trampoline. Stage coroutine arguments on the protected main
// stack and use lua_checkstack + lua_xmove. Move results back before inspecting
// them. Never use lua_settop across to-be-closed slots outside protection.
// Keep cleanup records outside the jump target. Restore stack heights, drop
// unpublished roots and free scratch on failure. Error formatting can itself
// fail: return a fixed memory status without allocating in that case.

// red/src/plugin/lua/mod.rs and value.rs use these limits even
// when the caller selects a different VM heap or instruction budget.
enum {
    RED_HOOK_INTERVAL = 500,
    RED_PAYLOAD_LIMIT = 64 * 1024 * 1024,
    RED_TABLE_DEPTH = 64
};

enum red_lua_status {
    RED_OK = 0,       // complete reply, including an empty reply
    RED_ERROR,        // diagnostic text, including traceback where applicable
    RED_REFUSED,      // path, runtime flag, reason text
    RED_MEMORY,       // no payload
    RED_INVALID       // invalid state, root, callback, operation or packet
};

// Packets use little-endian 64-bit integers and IEEE doubles. Bytes/text =
// u64 length + bytes, lists = u64 count + elements, flags and tags = u8.
// Reject truncation, extra input, arithmetic overflow and unchecked lengths.
// Text may contain NUL. Chunk names must be checked before NUL termination.
enum red_lua_tag {
    RED_NIL, RED_NULL, RED_FALSE, RED_TRUE,
    RED_INT, RED_FLOAT, RED_STRING, // i64, f64, bytes (Lua strings needn't be UTF-8)
    RED_ARRAY, RED_OBJECT,          // list of data, list of (key bytes, data)
    RED_FUNCTION, RED_TABLE, RED_OTHER // u64 root, allowed only in raw values
};

// Refusal path = list of steps (0 + field text, 1 + one-based u64 index).
// Follow Lua traversal order when finding the first refusal. Check ancestors
// before depth. Charge sizeof(Rust HostValue) per visited node and raw byte
// lengths of strings and keys, even for shared subtrees. Bound the walk in C
// before expanding aliases. Blood owns sorting, formatting and JSON parsing.
// The 64-table read limit does not apply to pushing serde_json decode results.

// Each line gives target, remaining input -> output. Unused target is zero.
// "root" is a u64 token, "values" a list of tagged raw values. A turn is
// suspension root (zero when finished) followed by values. A count of
// UINT64_MAX instead signals a module request followed by the name text.
enum red_lua_operation {
    RED_MEMORY_USED,       // 0 -> u64 bytes
    RED_RELEASE,           // root -> empty
    RED_RETAIN,            // value root -> independent root
    RED_GLOBALS,           // 0 -> root
    RED_CREATE_TABLE,      // 0 -> root
    RED_GET,               // table, raw flag + key -> value
    RED_SET,               // table, raw flag + key + value -> empty
    RED_RAW_LEN,           // table -> u64
    RED_PAIRS,             // table -> list of (key, value)
    RED_MARK_ARRAY,        // table -> empty
    RED_LOAD,              // environment, source text + chunk name -> root (mode "t")
    RED_INFO,              // function -> optional source, optional line (flag + payload)
    RED_BEGIN_TURN,        // 0 -> empty
    RED_CALL,              // function, arguments -> values
    RED_START,             // function, arguments -> turn
    RED_RESUME,            // suspension, arguments -> turn
    RED_TO_LUA,            // 0, data -> value
    RED_FROM_LUA,          // 0, value -> data
    RED_INSTALL_DATA,      // red -> empty
    RED_ENVIRONMENT,       // 0 -> sandbox root
    RED_INSTALL_REQUIRE,   // environment, red table root -> gate table root
    RED_RESUME_MODULE,     // module request, source text + chunk name -> turn
    RED_MODULE_ERROR       // module request, complete error text -> turn
};

// Caller owns the resulting state until close. Zero means creation failed
// with no surviving allocation. lua_newstate handles its own bootstrap OOM.
// Open base and the five selected libraries under protection, then enforce
// the allocator ceiling. The count hook tests the old count every 500 steps.
uint64_t red_lua_open(uint64_t memory, uint64_t instructions);

// Consume the live state on its owning thread. Invalidate IDs before freeing
// roots, pending output and allocator. Lua protects finalizers during close.
// Wrong thread, reentrant or duplicate close is a contract violation.
void red_lua_close(uint64_t id);

// Borrow all buffers only for this call. Execute once. Return status and
// complete length, writing to output if it fits. Otherwise the state retains
// the entire reply until copy_reply or close. Block other runs until copied.
// Input roots stay live except RELEASE and a matching suspension (consumed on
// failure too). Output roots belong to caller upon delivery, until release or
// close. No partial list of roots may escape a failed operation.
int32_t red_lua_run(uint64_t id, uint32_t operation, uint64_t target,
                    const uint8_t *input, size_t input_len,
                    uint8_t *output, size_t capacity, uint64_t *length);

// Borrow output and drain the retained reply without rerunning Lua. Return
// RED_OK on copy, RED_INVALID without consuming it on a short or invalid call.
// The status and length from run still describe the copied packet.
int32_t red_lua_copy_reply(uint64_t id, uint8_t *output, size_t capacity);

enum red_lua_json_operation {
    RED_ENCODE, RED_DECODE
};

enum red_lua_response {
    RED_JSON_TEXT,      // raw UTF-8
    RED_JSON_DATA,      // one tagged data value
    RED_EXTERNAL_ERROR  // raw error text
};

// C owns one sink per invocation. Copy borrowed bytes into that sink, using
// only the C allocator. No Lua calls or nonlocal exits. Reject wrong types,
// duplicate replies, foreign threads and expired IDs. Return status to Blood.
int32_t red_lua_respond(uint64_t sink, uint32_t kind,
                        const uint8_t *bytes, size_t length);

// Blood export. Borrow input until return. Encode receives a status byte and
// data or refusal, decode receives raw string bytes after mlua coercion.
// Return respond's status. C consumes the reply and invalidates the sink on
// return. Only then may C push results or raise errors. Protect that work
// separately so even a failed push frees the reply. red.array stays in C.
int32_t red_lua_json(uint64_t sink, uint32_t operation,
                     const uint8_t *input, size_t length);

#endif
