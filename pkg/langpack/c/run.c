// Scoped query iteration from tree-sitter/reference/lib.rs. The cursor owns
// match.captures until the next call to next_match, even across batches.
#include "internal.h"

typedef struct {
    TSQueryCursor *cursor;
    TSQueryCursorOptions options;
    uint64_t end;
    TSQueryMatch match;
    bool pending, finished, cancelled;
} Run;

static bool expired(TSQueryCursorState *state) {
    Run *r = state->payload;
    r->cancelled = now_micros() >= r->end;
    return r->cancelled;
}

lp_handle lp_run_new(lp_handle query, lp_handle tree, const lp_node *node,
                     const lp_options *options) {
    Run *r = ts_calloc(1, sizeof *r);
    TSQueryCursor *c = r->cursor = ts_query_cursor_new();
    if (options->flags & LP_BYTES)
        ts_query_cursor_set_byte_range(c, options->byte_start, options->byte_end);
    if (options->flags & LP_ROWS)
        ts_query_cursor_set_point_range(c, (TSPoint){options->row_start, 0},
                                           (TSPoint){options->row_end, 0});
    if (options->flags & LP_LIMIT)
        ts_query_cursor_set_match_limit(c, options->match_limit);
    TSNode root = lp_restore_node(tree, node);
    if (options->flags & LP_TIMEOUT) {
        r->end = deadline(options->timeout_micros);
        r->options = (TSQueryCursorOptions){r, expired};
        ts_query_cursor_exec_with_options(c, (TSQuery *)query, root, &r->options);
    } else {
        ts_query_cursor_exec(c, (TSQuery *)query, root);
    }
    return (lp_handle)r;
}

uint32_t lp_run_batch(lp_handle run, lp_match *matches, size_t match_capacity,
                      lp_capture *captures, size_t capture_capacity, uint32_t *needed) {
    Run *r = (Run *)run;
    uint32_t count = 0, used = 0;
    *needed = 0;
    while (!r->finished && count < match_capacity) {
        if (!r->pending && !ts_query_cursor_next_match(r->cursor, &r->match)) {
            r->finished = true;
            break;
        }
        uint32_t n = r->match.capture_count;
        if (n > capture_capacity - used) {
            r->pending = true;
            if (!count) *needed = n;
            break;
        }
        r->pending = false;
        matches[count++] = (lp_match){r->match.pattern_index, used, n};
        for (uint32_t i = 0; i < n; i++) {
            const TSQueryCapture *capture = &r->match.captures[i];
            lp_store_node(capture->node, &captures[used].node);
            captures[used++].index = capture->index;
        }
    }
    return count;
}

uint32_t lp_run_delete(lp_handle run) {
    Run *r = (Run *)run;
    uint32_t flags = r->cancelled ? LP_CANCELLED : 0;
    if (ts_query_cursor_did_exceed_match_limit(r->cursor)) flags |= LP_EXCEEDED;
    ts_query_cursor_delete(r->cursor);
    ts_free(r);
    return flags;
}
