// Chunked TSInput and progress polling from tree-sitter/reference/lib.rs.
#include "internal.h"

typedef struct {
    const lp_chunk *chunks;
    size_t count, current;
    char scalar[4];
} Input;

lp_handle lp_parser_new(lp_handle language) {
    TSParser *parser = ts_parser_new();
    if (!ts_parser_set_language(parser, (TSLanguage *)language)) abort();
    return (lp_handle)parser;
}

void lp_parser_delete(lp_handle parser) { ts_parser_delete((TSParser *)parser); }

void lp_chunk_init(const uint8_t *bytes, size_t length, uint32_t start, lp_chunk *out) {
    *out = (lp_chunk){(uintptr_t)bytes, start, length};
}

static size_t seek(Input *input, uint32_t byte) {
    size_t lo = 0, hi = input->count;
    size_t i = input->current;
    while (lo < hi) {
        const lp_chunk *chunk = &input->chunks[i];
        if (byte < chunk->start) hi = i;
        else if (byte - chunk->start >= chunk->length) lo = i + 1;
        else return input->current = i;
        i = lo + (hi - lo) / 2;
    }
    return input->count;
}

static const char *read_chunk(void *payload, uint32_t byte, TSPoint point, uint32_t *length) {
    Input *input = payload;
    size_t i = seek(input, byte);
    *length = 0;
    if (i == input->count) return "";
    const lp_chunk *chunk = &input->chunks[i];
    uint32_t offset = byte - chunk->start;
    const char *s = (const char *)chunk->address + offset;
    *length = chunk->length - offset;
    if (*length >= sizeof(input->scalar) || i + 1 == input->count) return s;

    // The lexer retries at the first byte of a split scalar. Give that
    // retry enough bytes even if each continuation lives in its own chunk.
    memcpy(input->scalar, s, *length);
    while (*length < sizeof(input->scalar) && ++i < input->count) {
        chunk = &input->chunks[i];
        size_t n = sizeof(input->scalar) - *length;
        if (n > chunk->length) n = chunk->length;
        memcpy(input->scalar + *length, (const char *)chunk->address, n);
        *length += n;
    }
    return input->scalar;
}

static bool expired(TSParseState *state) {
    return now_micros() >= *(uint64_t *)state->payload;
}

lp_handle lp_parse(lp_handle parser, lp_handle old, const lp_chunk *chunks,
                   size_t count, uint32_t timed, uint64_t timeout_micros) {
    TSParser *p = (TSParser *)parser;
    Input source = {.chunks = chunks, .count = count};
    TSInput input = {.payload = &source, .read = read_chunk, .encoding = TSInputEncodingUTF8};
    uint64_t end = timed ? deadline(timeout_micros) : 0;
    TSParseOptions options = {.payload = &end, .progress_callback = timed ? expired : NULL};
    TSTree *tree = ts_parser_parse_with_options(p, (TSTree *)old, input, options);
    if (!tree) ts_parser_reset(p);
    lp_detach_input(p);
    return (lp_handle)tree;
}
