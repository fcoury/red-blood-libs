// Native boundary for tree-sitter/reference/lib.rs and red/src/highlighter.rs.
// Blood mirrors the fixed-width records in native.blood and tree.blood.
#ifndef RED_LANGPACK_H
#define RED_LANGPACK_H

#include <stddef.h>
#include <stdint.h>
#include "tree_sitter/api.h"

// Opaque addresses on 64-bit hosts. Zero denotes absence. Only the private
// extern service sees these. All output storage belongs to the caller.
// Every slice length/capacity counts elements, never bytes of a struct.
typedef uint64_t lp_handle;

typedef struct {
    uint32_t start_byte, end_byte;
    TSPoint start_position, end_position;
} lp_range;

typedef struct {
    uint32_t context[4];
    uint64_t id;
    lp_range range;
} lp_node;

typedef struct {
    lp_node node;
    uint32_t index;
} lp_capture;

typedef struct {
    uint32_t pattern, first, count;
} lp_match;

typedef struct {
    uint64_t address;
    uint32_t start, length;
} lp_chunk;

typedef struct {
    uint32_t kind, value_id;
} lp_step;

typedef struct {
    uint32_t flags, byte_start, byte_end, row_start, row_end, match_limit;
    uint64_t timeout_micros;
} lp_options;

enum { LP_BYTES = 1, LP_ROWS = 2, LP_LIMIT = 4, LP_TIMEOUT = 8 };
enum { LP_LIBRARY = 1, LP_SYMBOL, LP_VERSION };
enum { LP_NAMED = 1, LP_MISSING = 2, LP_EXTRA = 4, LP_HAS_ERROR = 8 };
enum { LP_PARENT, LP_CHILD, LP_FIELD, LP_NEXT, LP_PREV_NAMED, LP_NAMED_DESCENDANT };
enum { LP_DOWN, LP_ACROSS, LP_UP };
enum { LP_CAPTURE_NAME, LP_STRING };
enum { LP_EXCEEDED = 1, LP_CANCELLED = 2 };

// Optional host-supplied symbol table (weak default). Borrow the key, call
// only a known linked grammar function, return its static language or NULL.
const TSLanguage *lp_linked(const uint8_t *symbol, size_t length);

// Borrow strings. Use lp_linked for bundled, otherwise dlopen + dlsym.
// Return a validated process-lifetime language, pinning the library on
// success. On failure close any newly acquired library and return zero.
// Set error and abi, transferring an optional owned loader diagnostic.
lp_handle lp_load(uint32_t bundled, const uint8_t *path, size_t path_len,
                  const uint8_t *symbol, size_t symbol_len, uint32_t *error,
                  uint32_t *abi, lp_handle *diagnostic);

// Borrow a diagnostic. All text-copy operations return the full length,
// writing only when capacity suffices. No trailing NUL is copied.
uint64_t lp_diagnostic_text(lp_handle diagnostic, uint8_t *out, size_t capacity);
// Consume the diagnostic from a failed load.
void lp_diagnostic_delete(lp_handle diagnostic);
// Borrow a pinned language.
uint32_t lp_abi(lp_handle language);

// Borrow a validated language, return an owned parser with that language.
lp_handle lp_parser_new(lp_handle language);
// Consume the parser.
void lp_parser_delete(lp_handle parser);

// Borrow the underlying bytes THROUGH lp_parse. Blood pins the original
// source, checks contiguous coverage and u32 bounds, and scopes the table
// to one call. Never record the address of a temporary owned string.
void lp_chunk_init(const uint8_t *bytes, size_t length, uint32_t start, lp_chunk *out);
// Borrow parser exclusively, optional old tree, and sorted chunks. TSInput
// seeks by byte, returning EOF past the last chunk. No input pointer may be
// retained after return. Cancellation resets the parser. Return an owned tree or zero on
// cancellation. C progress callbacks use a saturating monotonic deadline.
// timed=0 disables polling, timed=1 with zero budget stops at the first poll.
lp_handle lp_parse(lp_handle parser, lp_handle old, const lp_chunk *chunks,
                   size_t count, uint32_t timed, uint64_t timeout_micros);

// Borrow tree, return an independently owned shallow copy.
lp_handle lp_tree_copy(lp_handle tree);
// Exclusively borrow tree and borrow edit. No node or cursor may be live.
void lp_tree_edit(lp_handle tree, const TSInputEdit *edit);
// Consume tree after all borrows have ended.
void lp_tree_delete(lp_handle tree);

// All node records borrow their tree. Restore TSNode.tree from that tree
// only. Store byte/point ranges once, including on the batched path.
void lp_root(lp_handle tree, lp_node *out);
// Borrow tree and node. Copy kind as for lp_diagnostic_text.
uint64_t lp_info(lp_handle tree, const lp_node *node, uint32_t *flags,
                 uint32_t *children, uint8_t *kind, size_t capacity);
// Borrow tree, node and field name. a is child index or start, b is end.
// Return 1 with a node borrowing tree, or 0 if absent.
uint32_t lp_relative(lp_handle tree, const lp_node *node, uint32_t relation,
                     uint32_t a, uint32_t b, const uint8_t *field, size_t length,
                     lp_node *out);

// Borrow node, return an owned traversal stack borrowing tree until delete.
lp_handle lp_walk_new(lp_handle tree, const lp_node *node);
// Borrow cursor, return a node borrowing its tree.
void lp_walk_node(lp_handle cursor, lp_node *out);
// Borrow cursor, copy field as above. UINT64_MAX means no field.
uint64_t lp_walk_field(lp_handle cursor, uint8_t *out, size_t capacity);
// Exclusively borrow cursor. Return 1 if it moved.
uint32_t lp_walk_move(lp_handle cursor, uint32_t direction);
// Consume cursor and release its traversal stack.
void lp_walk_delete(lp_handle cursor);

// Borrow language and source. Return an owned TSQuery or zero with
// TSQueryError and byte offset. Blood handles diagnostics and predicates.
lp_handle lp_query_new(lp_handle language, const uint8_t *source, size_t length,
                       uint32_t *error, uint32_t *offset);
// Borrow query, copy counts.
void lp_query_counts(lp_handle query, uint32_t *patterns, uint32_t *captures, uint32_t *strings);
// Borrow query, copy the selected name or literal as for lp_diagnostic_text.
uint64_t lp_query_text(lp_handle query, uint32_t kind, uint32_t index,
                       uint8_t *out, size_t capacity);
// Borrow query, return step count and pattern start byte. Copy all steps if
// they fit, including Done delimiters. Types match TSQueryPredicateStepType.
uint32_t lp_query_steps(lp_handle query, uint32_t pattern, uint32_t *start,
                        lp_step *out, size_t capacity);
// Consume query after all runs, or on failure to compile a Blood predicate.
void lp_query_delete(lp_handle query);

// Return an owned run borrowing tree and query until lp_run_delete.
// Copy options and node. Keep TSQueryCursorOptions and progress payload
// at stable addresses inside the run. Time budgets follow lp_parse.
lp_handle lp_run_new(lp_handle query, lp_handle tree, const lp_node *node,
                     const lp_options *options);
// Exclusively borrow run. Fill caller buffers with complete matches in
// discovery order. Copy captures BEFORE advancing the native iterator.
// first/count index this call's capture buffer. Return the match count.
// Hold a pending match in the cursor if it will not fit. On zero return,
// needed > 0 requests a larger capture buffer, needed == 0 means finished.
// Latch the first false next_match even after a partial batch. A cancelled
// iterator must not resume on the next call. Capacities must fit u32 and
// match capacity must be positive. No caller buffer is retained.
uint32_t lp_run_batch(lp_handle run, lp_match *matches, size_t match_capacity,
                      lp_capture *captures, size_t capture_capacity, uint32_t *needed);
// Consume run even on early stop. Return LP_EXCEEDED and LP_CANCELLED flags.
uint32_t lp_run_delete(lp_handle run);

#endif
