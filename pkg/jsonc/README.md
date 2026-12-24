# jsonc

`jsonc.strip_comments` replaces each byte of a `//`, `#` or `/* … */` comment
with a space. Double-quoted strings stay intact, and a JSON parser can still
report errors at the original byte offsets.

```blood
let text = jsonc.strip_comments(r##"{"color":/*bg*/"#123"}"##)?
assert text == r##"{"color":      "#123"}"##
```

A stray slash or an unfinished string or block comment raises `std.Malformed`.
Line comments can end at EOF. JSON validation is left to the parser.

Ported from [json_comments 0.2.2](../../third_party/json_comments/lib.rs)
with its default settings, under the [Apache 2.0 license](LICENSE).
