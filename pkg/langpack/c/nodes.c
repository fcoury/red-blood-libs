// Tree ownership, borrowed nodes and walks from tree-sitter/reference/lib.rs.
#include "internal.h"

lp_handle lp_tree_copy(lp_handle tree) { return (lp_handle)ts_tree_copy((TSTree *)tree); }
void lp_tree_delete(lp_handle tree) { ts_tree_delete((TSTree *)tree); }
void lp_tree_edit(lp_handle tree, const TSInputEdit *edit) { ts_tree_edit((TSTree *)tree, edit); }

void lp_store_node(TSNode n, lp_node *out) {
    memcpy(out->context, n.context, sizeof n.context);
    out->id = (uintptr_t)n.id;
    out->range = (lp_range){ts_node_start_byte(n), ts_node_end_byte(n),
                            ts_node_start_point(n), ts_node_end_point(n)};
}

TSNode lp_restore_node(lp_handle tree, const lp_node *node) {
    TSNode n = {.id = (void *)node->id, .tree = (TSTree *)tree};
    memcpy(n.context, node->context, sizeof n.context);
    return n;
}

void lp_root(lp_handle tree, lp_node *out) {
    lp_store_node(ts_tree_root_node((TSTree *)tree), out);
}

uint64_t lp_info(lp_handle tree, const lp_node *node, uint32_t *flags,
                 uint32_t *children, uint8_t *kind, size_t capacity) {
    TSNode n = lp_restore_node(tree, node);
    *flags = (ts_node_is_named(n) ? LP_NAMED : 0) |
             (ts_node_is_missing(n) ? LP_MISSING : 0) |
             (ts_node_is_extra(n) ? LP_EXTRA : 0) |
             (ts_node_has_error(n) ? LP_HAS_ERROR : 0);
    *children = ts_node_child_count(n);
    const char *name = ts_node_type(n);
    return copy_text(name, strlen(name), kind, capacity);
}

uint32_t lp_relative(lp_handle tree, const lp_node *node, uint32_t relation,
                     uint32_t a, uint32_t b, const uint8_t *field, size_t length,
                     lp_node *out) {
    TSNode n = lp_restore_node(tree, node);
    switch (relation) {
        case LP_PARENT: n = ts_node_parent(n); break;
        case LP_CHILD: n = ts_node_child(n, a); break;
        case LP_FIELD: n = ts_node_child_by_field_name(n, (const char *)field, length); break;
        case LP_NEXT: n = ts_node_next_sibling(n); break;
        case LP_PREV_NAMED: n = ts_node_prev_named_sibling(n); break;
        case LP_NAMED_DESCENDANT: n = ts_node_named_descendant_for_byte_range(n, a, b); break;
        default: abort();
    }
    if (ts_node_is_null(n)) return 0;
    lp_store_node(n, out);
    return 1;
}

lp_handle lp_walk_new(lp_handle tree, const lp_node *node) {
    TSTreeCursor *cursor = ts_malloc(sizeof *cursor);
    *cursor = ts_tree_cursor_new(lp_restore_node(tree, node));
    return (lp_handle)cursor;
}

void lp_walk_node(lp_handle cursor, lp_node *out) {
    lp_store_node(ts_tree_cursor_current_node((TSTreeCursor *)cursor), out);
}

uint64_t lp_walk_field(lp_handle cursor, uint8_t *out, size_t capacity) {
    const char *s = ts_tree_cursor_current_field_name((TSTreeCursor *)cursor);
    return s ? copy_text(s, strlen(s), out, capacity) : UINT64_MAX;
}

uint32_t lp_walk_move(lp_handle cursor, uint32_t direction) {
    TSTreeCursor *c = (TSTreeCursor *)cursor;
    switch (direction) {
        case LP_DOWN: return ts_tree_cursor_goto_first_child(c);
        case LP_ACROSS: return ts_tree_cursor_goto_next_sibling(c);
        case LP_UP: return ts_tree_cursor_goto_parent(c);
        default: abort();
    }
}

void lp_walk_delete(lp_handle cursor) {
    ts_tree_cursor_delete((TSTreeCursor *)cursor);
    ts_free((void *)cursor);
}
