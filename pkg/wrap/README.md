# wrap

Red uses `wrap.lines` for inline comments, paragraph reflow, plugin status
and diagnostics. The width counts terminal cells, including indentation.
Each line feed starts a new line, and a final line feed leaves an empty line.

```blood
let text = "To be, or not to be: that is the question"
assert wrap.lines(text, wrap.Options { width: 10 }) == [
    "To be,", "or not to", "be: that", "is the", "question"
]
assert wrap.lines(text, wrap.Options { width: 10, algorithm: .FirstFit }) == [
    "To be, or", "not to be:", "that is", "the", "question"
]
```

The default `.OptimalFit` balances gaps across a paragraph. `.FirstFit`
packs each line as it goes. Inline comments use `.FirstFit` with
`split_at_hyphens: false`. Reflow also sets `break_words: false` so a
long word can extend past the margin.

[Unicode line breaks](../unicode/README.md#line-breaks) are computed with
ANSI escapes removed. The output keeps the original escapes. Widths add
up character by character, so a joined emoji can take more cells here
than in the editor's other width calculations.

Ported from [textwrap 0.16.1](../../third_party/textwrap/) and
[smawk 0.3.2](../../third_party/smawk/) by Martin Geisler. See the MIT
licences for [textwrap](LICENSE-textwrap) and [smawk](LICENSE-smawk).

## Checking the port

From the project root, regenerate the differences between unicode-width
0.1.12 and 0.2.1, then compare every character width and all four wrapping
modes with the Rust fixtures.

```sh
tools/limited --gb 4 --seconds 60 -- pkg/wrap/make-width-table
tools/limited --gb 4 --seconds 60 -- blood test pkg/wrap
```

The benchmarks use the 402-byte and 4,020-byte messages from
[wrap-speed](../../tools/recorder/crates/src/wrap.rs). Status and diagnostics
share one timing because the recorder gives both the same indents.
Divide each `min_ns_per_iter` by 200 for the best time per wrap in nanoseconds.

```sh
tools/limited --gb 4 --seconds 60 -- blood --json bench pkg/wrap --samples 30 --min-ms 1
```
