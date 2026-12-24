# Unicode for red

This package measures terminal text, finds places to wrap a line, and checks
which characters may continue an identifier. Each operation follows the Rust
crate pinned by red, including its Unicode version.

## Terminal widths

`char_width` gives the cell count for a single code point, or `.None` for a
control character. Ambiguous characters count as narrow. Use `text_width`
for a string because sequences such as joined emoji can share cells.

```blood
assert unicode.char_width(0x754c) == .Some(2)  // 界
assert unicode.char_width('\n') == .None
assert unicode.text_width("a界") == 3
assert unicode.text_width("👩‍💻") == 2
```

## Line breaks

`break_class` returns the line break property of a code point. `line_breaks`
applies the [Unicode line breaking rules](https://www.unicode.org/reports/tr14/)
and treats complex-context characters (SA) as alphabetic (AL), as the crate
does. The caller chooses among the allowed breaks to fit the available cells.

Each `byte` is the UTF-8 offset where the next line would start. Every nonempty
string ends with a mandatory break. Empty input gives an empty vector.

```blood
assert unicode.break_class('\n') == .LineFeed
assert unicode.line_breaks("é b") == [
    unicode.LineBreak { byte: 3, mandatory: false },
    unicode.LineBreak { byte: 4, mandatory: true },
]
```

ASCII indexes the class data directly. In [the pair table](line_break_pairs.blood),
read the row for the current state and the column for the incoming class.
For example, the `SP` row under `AL` gives `A_AL`, allowing a break and moving
to the alphabetic state. The scan tracks a preceding zero-width joiner separately
because it suppresses optional breaks.

## Identifier characters

`is_identifier_part` tests the Unicode `XID_Continue` property. Digits and
combining marks can continue a name even when they cannot start one.

```blood
assert unicode.is_identifier_part(std.text.Char('7'))
assert unicode.is_identifier_part(std.text.Char(0x0301))
assert !unicode.is_identifier_part(std.text.Char('-'))
```

`is_alphanumeric` is Rust's `char::is_alphanumeric`. Blood's own function knows a newer
Unicode version, and answers differently for 12,833 characters.

## Table sources

| Operation | Rust source | Unicode version | Licence files |
| --- | --- | --- | --- |
| Widths | [unicode-width 0.2.1](../../third_party/unicode-width/tables.rs) | 16.0.0 | [unicode-width](licenses/unicode-width/) |
| Line breaks | [unicode-linebreak 0.1.5](../../third_party/unicode-linebreak/lib.rs) | 15.0.0 | [unicode-linebreak](licenses/unicode-linebreak/) |
| Identifiers | [unicode-ident 1.0.26](../../third_party/unicode-ident/tables.rs) | 18.0.0 | [unicode-ident](licenses/unicode-ident/) |

The generators read the vendored `tables.rs` files offline. Line breaking also
uses the class names and flags in [shared.rs](../../third_party/unicode-linebreak/shared.rs).
The width generator selects the non-CJK tables. The identifier generator keeps
only the bitmaps used by `XID_Continue`.

Run these commands from the repository root to regenerate the tables and
compare the package with the recorded Rust results in [fixtures](fixtures/).

```sh
tools/limited --gb 4 --seconds 60 -- pkg/unicode/make-width-tables
tools/limited --gb 4 --seconds 60 -- pkg/unicode/make-text-tables
tools/limited --gb 4 --seconds 60 -- blood test pkg/unicode
```
