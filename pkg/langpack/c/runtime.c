// The runtime in one piece, as the Rust tree-sitter crate builds it.
#include "langpack.h"
// Specializing the generic sibling iterator for the forward direction
// removes its indirect call on every step through a query.
#include "tree_cursor.h"
__attribute__((flatten, always_inline)) TreeCursorStep ts_tree_cursor_goto_next_sibling_internal(TSTreeCursor *);
__attribute__((flatten)) static inline bool ts_query_cursor__advance(TSQueryCursor *, bool);
#include "lib.c"

// Reset doesn't forget the last TSInput, and resetting to the same
// position can keep a chunk. Only this translation unit sees the lexer.
void lp_detach_input(TSParser *parser) {
    ts_lexer_set_input(&parser->lexer, (TSInput){0});
#ifdef LP_CHECK
    assert(!parser->lexer.chunk && !parser->lexer.input.payload);
    assert(!parser->parse_state.payload && !parser->parse_options.payload);
#endif
}

// Keep the batched capture loop and the runtime's small node accessors
// visible to the optimizer without depending on link-time optimization.
#include "nodes.c"
#include "run.c"
