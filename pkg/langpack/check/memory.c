// Native lifetime and cancellation tests for tree-sitter/reference/lib.rs.
#include "langpack.h"
#include <assert.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

const TSLanguage *tree_sitter_rust(void);

// One tick to arm a deadline and one per poll. No timing races under TSan.
static _Thread_local uint64_t ticks;
uint64_t now_micros(void) { return ++ticks; }

static atomic_int live;
static void *allocate(size_t n) {
    void *p = malloc(n);
    assert(p && ++live < 100000);
    return p;
}

static void *zeroed(size_t n, size_t size) {
    void *p = calloc(n, size);
    assert(p && ++live < 100000);
    return p;
}

static void release(void *p) {
    if (p) assert(--live >= 0);
    free(p);
}

static void *resize(void *p, size_t n) {
    if (!p) return allocate(n);
    if (!n) { release(p); return NULL; }
    p = realloc(p, n);
    assert(p);
    return p;
}

static lp_handle load(const char *file, const char *name, uint32_t expected) {
    uint32_t code, abi;
    lp_handle diagnostic;
    lp_handle language = lp_load(!file, (const uint8_t *)file, file ? strlen(file) : 0,
                                 (const uint8_t *)name, strlen(name), &code, &abi, &diagnostic);
    assert(code == expected && !!language == !expected);
    if (code == LP_VERSION) assert(abi == 999);
    if (code == LP_SYMBOL || code == LP_LIBRARY) {
        uint8_t buffer[4096];
        assert(diagnostic);
        size_t n = lp_diagnostic_text(diagnostic, NULL, 0);
        assert(n && n <= sizeof buffer);
        assert(lp_diagnostic_text(diagnostic, buffer, n) == n);
        lp_diagnostic_delete(diagnostic);
    } else assert(!diagnostic);
    return language;
}

static lp_handle parse(lp_handle parser, lp_handle old, const char *s) {
    lp_chunk chunk;
    lp_chunk_init((const uint8_t *)s, strlen(s), 0, &chunk);
    lp_handle tree = lp_parse(parser, old, &chunk, 1, 0, 0);
    assert(tree);
    return tree;
}

static lp_node root(lp_handle tree) {
    lp_node node;
    lp_root(tree, &node);
    return node;
}

static void valid(lp_handle tree, size_t size) {
    assert(tree);
    lp_node n = root(tree);
    uint32_t flags, children;
    assert(lp_info(tree, &n, &flags, &children, NULL, 0));
    assert(n.range.end_byte == size && !(flags & LP_HAS_ERROR));
}

static void chunks(lp_handle rust) {
    lp_handle parser = lp_parser_new(rust);
    const char text[] = "fn été世() { let x = \"🌍\"; }";
    enum { size = sizeof(text) - 1 };
    lp_chunk pieces[size];
    for (size_t i = 0; i < size; i++)
        lp_chunk_init((const uint8_t *)&text[i], 1, i, &pieces[i]);

    lp_handle tree = parse(parser, 0, text);
    valid(tree, size);
    for (int i = 0; i < 2; i++) {
        lp_handle split = lp_parse(parser, i ? tree : 0, pieces, size, 0, 0);
        valid(split, size);
        lp_handle whole = parse(parser, split, text);
        valid(whole, size);
        lp_tree_delete(split);
        lp_tree_delete(whole);
    }
    TSInputEdit remove = {0, size, 0, {0,0}, {0,size}, {0,0}};
    lp_tree_edit(tree, &remove);
    for (int i = 0; i < 2; i++) {
        lp_handle empty = lp_parse(parser, i ? tree : 0, NULL, 0, 0, 0);
        valid(empty, 0);
        lp_tree_delete(empty);
    }
    lp_tree_delete(tree);
    lp_parser_delete(parser);
}

static lp_handle query(lp_handle language, const char *s) {
    uint32_t code, offset;
    lp_handle q = lp_query_new(language, (const uint8_t *)s, strlen(s), &code, &offset);
    assert(q && !code);
    return q;
}

static lp_handle start(lp_handle q, lp_handle tree, lp_options options) {
    lp_node node = root(tree);
    return lp_run_new(q, tree, &node, &options);
}

static unsigned drain(lp_handle run, uint32_t flags) {
    lp_match matches[13];
    lp_capture captures[13];
    uint32_t count, needed, total = 0;
    while ((count = lp_run_batch(run, matches, 13, captures, 13, &needed))) {
        for (unsigned i = 0; i < count; i++) {
            assert(matches[i].first == i && matches[i].count == 1);
            assert(captures[i].node.range.start_byte == 1 + 2 * total);
            assert(++total <= 2000);
        }
    }
    assert(!needed);
    uint64_t before = ticks;
    assert(!lp_run_batch(run, matches, 13, captures, 13, &needed) && !needed);
    assert(ticks == before && lp_run_delete(run) == flags);
    return total;
}

static void cancel(lp_handle json) {
    enum { numbers = 2000 };
    char text[2 * numbers + 2] = "[";
    for (int i = 0; i < numbers; i++) memcpy(text + 1 + 2*i, "1,", 2);
    text[2 * numbers] = ']';
    lp_chunk chunk;
    lp_chunk_init((const uint8_t *)text, strlen(text), 0, &chunk);
    lp_handle parser = lp_parser_new(json);
    lp_handle q = query(json, "(number) @n");
    for (unsigned budget = 0; budget <= 5; budget += 5) {
        ticks = 0;
        assert(!lp_parse(parser, 0, &chunk, 1, 1, budget));
        assert(ticks == (budget ? 1 + budget : 2));
        lp_handle small = parse(parser, 0, "false");
        valid(small, 5);
        lp_tree_delete(small);

        lp_handle tree = lp_parse(parser, 0, &chunk, 1, 1, UINT64_MAX);
        valid(tree, strlen(text));
        ticks = 0;
        lp_options timed = {.flags = LP_TIMEOUT, .timeout_micros = budget};
        unsigned got = drain(start(q, tree, timed), LP_CANCELLED);
        assert(got < numbers && (!budget || got > 0));
        assert(ticks == (budget ? 1 + budget : 2));
        assert(drain(start(q, tree, (lp_options){0}), 0) == numbers);
        lp_tree_delete(tree);
    }
    lp_query_delete(q);
    lp_parser_delete(parser);
}

static void copies(lp_handle json) {
    lp_handle parser = lp_parser_new(json);
    lp_handle tree = parse(parser, 0, "[1,2]");
    lp_handle copy = lp_tree_copy(tree);
    lp_handle other = lp_tree_copy(copy);
    lp_node node = root(copy);
    lp_handle walk = lp_walk_new(copy, &node);
    lp_handle q = query(json, "(number) @a @b");
    lp_handle run = start(q, copy, (lp_options){0});
    lp_match m;
    lp_capture c[2];
    uint32_t needed;
    assert(!lp_run_batch(run, &m, 1, c, 1, &needed) && needed == 2);

    lp_tree_edit(tree, &(TSInputEdit){1, 2, 4, {0,1}, {0,2}, {0,4}});
    lp_tree_delete(other);
    lp_tree_delete(tree);
    lp_parser_delete(parser);
    assert(lp_walk_move(walk, LP_DOWN));
    lp_walk_node(walk, &node);
    assert(node.range.end_byte == 5);
    assert(lp_run_batch(run, &m, 1, c, 2, &needed) == 1 && m.count == 2);
    assert(c[0].node.range.start_byte == 1 && c[1].node.id == c[0].node.id);
    assert(!lp_run_delete(run)); // Stop before the second match.
    lp_walk_delete(walk);
    lp_query_delete(q);
    lp_tree_delete(copy);
}

static void edits(lp_handle json) {
    lp_handle parser = lp_parser_new(json);
    lp_handle tree = parse(parser, 0, "[1,2]");
    for (unsigned i = 0; i < 500; i++) {
        lp_tree_edit(tree, &(TSInputEdit){1, 2, 2, {0,1}, {0,2}, {0,2}});
        lp_handle next = parse(parser, tree, i % 2 ? "[1,2]" : "[3,2]");
        lp_tree_delete(tree);
        tree = next;
        lp_handle q = query(json, "(number) @n");
        assert(drain(start(q, tree, (lp_options){0}), 0) == 2);
        lp_query_delete(q);
    }
    lp_tree_delete(tree);
    lp_parser_delete(parser);
}

typedef struct { lp_handle tree, query; } Reader;

static void *read_copy(void *arg) {
    Reader *r = arg;
    for (int i = 0; i < 200; i++)
        assert(drain(start(r->query, r->tree, (lp_options){0}), 0) == 3);
    lp_tree_delete(r->tree);
    return NULL;
}

static void concurrent(lp_handle json) {
    lp_handle parser = lp_parser_new(json);
    lp_handle tree = parse(parser, 0, "[1,2,3]");
    lp_handle q = query(json, "(number) @n");
    Reader readers[] = {{lp_tree_copy(tree), q}, {lp_tree_copy(tree), q}};
    lp_tree_delete(tree);
    lp_parser_delete(parser);
    pthread_t threads[2];
    for (int i = 0; i < 2; i++) assert(!pthread_create(&threads[i], NULL, read_copy, &readers[i]));
    for (int i = 0; i < 2; i++) assert(!pthread_join(threads[i], NULL));
    lp_query_delete(q);
}

int main(int argc, char **argv) {
    alarm(20);
    assert(argc == 3);
    ts_set_allocator(allocate, zeroed, resize, release);
    load("pkg/langpack/no-file", "missing", LP_LIBRARY);
    load("pkg/langpack/c/langpack.h", "missing", LP_LIBRARY);
    load(argv[1], "missing", LP_SYMBOL);
    load(argv[1], "wrong_version", LP_VERSION);
    lp_handle json = load(NULL, "tree_sitter_json", 0);
    chunks((lp_handle)tree_sitter_rust());
    cancel(json);
    copies(json);
    edits(json);
    concurrent(json);
    assert(live == 0);
    printf("%s passed, %d outstanding allocations\n", argv[2], live);
}
