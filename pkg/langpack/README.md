# langpack

Red uses tree-sitter to parse UTF-8 documents and find syntax nodes. The
runtime and Rust binding are [tree-sitter 0.25.10](vendor/tree-sitter/VERSION).
The Blood binding accepts strings or a `TextSource` such as a rope. Byte
ranges are half-open. Rows and byte columns start at zero.

Build the example grammar from the workspace root with
`clang -shared -fPIC third_party/grammars/json/src/parser.c -o json.so`.
In a Blood test or host entry with FFI access, insert a digit and query the
updated tree.

```blood
provide { langpack.Runtime } {
    let json = langpack.Language.load("./json.so", "tree_sitter_json")?
    let parser = langpack.Parser.new(json)
    defer langpack.Parser.close(move parser)
    let old = parser.parse("[1]", .None, .None)?
    defer langpack.Tree.close(move old)

    let at = langpack.Point { row: 0, column: 2 }
    old.edit(langpack.InputEdit {
        start_byte: 2, old_end_byte: 2, new_end_byte: 3,
        start_position: at, old_end_position: at,
        new_end_position: langpack.Point { row: 0, column: 3 }
    })
    let text = "[12]"
    let tree = parser.parse(text, .Some(old), .None)?
    defer langpack.Tree.close(move tree)

    let query = langpack.Query.new(json, "(number) @value")?
    defer langpack.Query.close(move query)
    let cursor = langpack.QueryCursor.new()
    let count: u64 = 0
    let status = cursor.matches(query, tree.root_node(), text, langpack.QueryOptions {}) { found =>
        let range = found.capture(0).node.range()
        assert text[range.start_byte..range.end_byte] == "12"
        count += 1
        true
    }
    assert count == 1 && !status.cancelled && !status.exceeded
}
```

## Adding a language

Use a generated parser compatible with ABI 13 through 15. Compile its
`src/parser.c` and any external scanner. For a dynamic grammar, approve
the library, its dependencies and its exact entry point before loading.
Keep the approved file immutable. Loading executes native code, and
successful loads stay pinned for the process lifetime.

For a bundled grammar, link those sources into the host and add the
entry point to the host's strong `lp_linked` definition. See
[the JSON example](check/linked.c). The default returns NULL. Use
`Language.bundled("tree_sitter_json")` in place of `Language.load`.
Compile the grammar's own query text with `Query.new`.

## Ownership and threading

- Copy a `Language` freely. Give each parsing worker its own `Parser`.
  Keep chunk storage alive and stable through each call. A cancelled parse
  discards its partial work. The parser can then read another document.
- Edit the old tree for every text change before incremental parsing.
  Use `Tree.duplicate` for each concurrent reader. Nodes and tree cursors
  borrow a particular tree. End those borrows before editing or closing it.
- Share an immutable compiled query with `Query.share`. Give each reader
  its own `QueryCursor`. Close every query reference, tree, tree cursor
  and parser exactly once.
- A match borrows a batch for one visitor call. Copy ranges or indices to
  keep them. Return false to stop. `Query.metadata` lends the capture names
  and patterns. Text predicates filter matches, while properties and other
  predicates are left to the application. Timeouts are polled by the
  runtime and do not interrupt a visitor.

## Checks and timings

Run these commands from the workspace root.

```sh
tools/limited --gb 4 --seconds 60 -- blood test pkg/langpack
tools/limited --gb 4 --seconds 60 -- pkg/langpack/check-memory
tools/limited --gb 4 --seconds 60 -- blood test pkg/langpack/bench.blood --release --show-output
```

The memory check links JSON and Rust, counts allocations, and advances
a test clock once per progress poll. It runs under ASan and UBSan together
and again under TSan.

The benchmark uses `std.perf.Bencher` inside a test to access the fixture
files and native runtime. It reports minimum nanoseconds per iteration.
The same 600 copies of `sample.rs` are read whole and at 1,000-byte
intervals rounded to UTF-8 boundaries. The extra timing leaves regex
predicates as metadata to estimate filtering overhead. It also delivers
the matches that would have been rejected.

## Licenses

[MIT](LICENSE) covers red and tree-sitter. The separately linked
[grammars](../../third_party/grammars/VERSION) are MIT licensed. See the
[Rust](../../third_party/grammars/rust/LICENSE) and
[Python](../../third_party/grammars/python/LICENSE) notices. The JSON and
Markdown distributions here omit license files. Blood's regex package has
an [MIT license](../../third_party/blood-packages/LICENSE) and
[third-party notices](../../third_party/blood-packages/THIRD-PARTY-NOTICES.md).
