# rope

The text of a document. Edits, and conversions between characters, bytes,
lines and UTF-16 units, stay fast in files of many megabytes.

```blood
let text = rope.Rope.from_str("one\ntwo\n")
text.insert(4, "and ")
assert text.line(1).to_str() == "and two\n"
assert text.line_to_char(2) == 12
text.remove(0, 4)
assert text.eq_str("and two\n")
```

Positions count Unicode characters from zero, and ranges exclude their end.
A line includes its line break, LF or CRLF. Any other character is text, unlike
in Ropey, which also breaks lines at a lone CR, VT, FF, NEL, U+2028 and U+2029
unless its default features are off. After a final line break comes one more,
empty line.

A bad position stops the program. For positions from outside, such as a
plugin or a language server, use the variants with `get_` and `try_`, which
return an Option. A `Slice` borrows from its rope and has the same methods
for reading. `chunks` gives the text piece by piece without copying it.

| Files | Hold |
|---|---|
| `rope`, `slice`, `convert`, `iterate`, `edit` | What users call |
| `tree`, `blocks`, `balance` | Text blocks and the tree of counts above them |
| `seek`, `chunks`, `scan` | Finding a position, and counting inside a block |

Names, results and part of the structure follow
[ropey 1.6.1](https://crates.io/crates/ropey) by Nathan Vegdahl, which red
uses. See the [MIT license](LICENSE). Blocks live in one buffer here, instead
of nodes with shared ownership.
`fixtures/edits.jsonl` has ropey's answers after random edits, recorded by
`tools/recorder/record-rope`. `record-rope speed` times ropey.
