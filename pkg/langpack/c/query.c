// Query compilation and predicate steps from tree-sitter/reference/lib.rs.
#include "internal.h"

lp_handle lp_query_new(lp_handle language, const uint8_t *source, size_t length,
                       uint32_t *error, uint32_t *offset) {
    TSQueryError code = TSQueryErrorNone;
    TSQuery *q = ts_query_new((TSLanguage *)language, (const char *)source, length, offset, &code);
    *error = code;
    return (lp_handle)q;
}

void lp_query_counts(lp_handle query, uint32_t *patterns, uint32_t *captures, uint32_t *strings) {
    TSQuery *q = (TSQuery *)query;
    *patterns = ts_query_pattern_count(q);
    *captures = ts_query_capture_count(q);
    *strings = ts_query_string_count(q);
}

uint64_t lp_query_text(lp_handle query, uint32_t kind, uint32_t index,
                       uint8_t *out, size_t capacity) {
    TSQuery *q = (TSQuery *)query;
    uint32_t len;
    const char *s = kind == LP_CAPTURE_NAME ? ts_query_capture_name_for_id(q, index, &len)
                                            : ts_query_string_value_for_id(q, index, &len);
    return copy_text(s, len, out, capacity);
}

uint32_t lp_query_steps(lp_handle query, uint32_t pattern, uint32_t *start,
                        lp_step *out, size_t capacity) {
    TSQuery *q = (TSQuery *)query;
    *start = ts_query_start_byte_for_pattern(q, pattern);
    uint32_t count;
    const TSQueryPredicateStep *steps = ts_query_predicates_for_pattern(q, pattern, &count);
    if (count <= capacity) {
        for (uint32_t i = 0; i < count; i++)
            out[i] = (lp_step){steps[i].type, steps[i].value_id};
    }
    return count;
}

void lp_query_delete(lp_handle query) { ts_query_delete((TSQuery *)query); }
