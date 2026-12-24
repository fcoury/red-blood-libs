# What Rust red's tree-sitter does

`tools/recorder/record-crates syntax-trees` and `syntax-queries` write these files with the tree-sitter crate 0.25.10. The code is in `tools/recorder/crates/src/syntax.rs`.

## `trees.jsonl`

A line with `tree` starts a language, and has the whole tree of its text in `texts/`: one line for each node, indented by its depth, as `field: kind start-end marks row:column-row:column`. The kind is in quotes if the node has no name. The marks are `missing`, `extra` and `error`.

Each of the 60 lines after it is an edit of the text as the last one left it. It replaces the bytes `start` to `end` by `new_text`, and the new text is parsed with the old tree.

- `hash`: FNV-1a with 64 bits, over the lines of the new tree joined by line feeds.
- `lookups`: `found` is the smallest named node around a range of bytes, then its parent, first child, last child, next sibling, previous named sibling, and the children in the fields `name` and `body`.

## `queries.jsonl`

Each line runs one query over a whole text, with these limits: `bytes` (a range), `rows` (from, to), `limit` (the match limit), and `stop` (cancel when tree-sitter asks for the first time).

- `error`: the query was refused. `shown` is the text that red shows.
- `captures`: the capture names. `patterns`: for each pattern its `#set!` settings as `[key, value, capture]`, its `#is?` conditions, and the other predicates that tree-sitter doesn't know.
- `matches`: `[pattern, [[capture, start, end], …]]`, after the text conditions such as `#eq?` were applied.
- `exceeded`: whether the match limit was reached.
