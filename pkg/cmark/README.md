# cmark

Red uses this CommonMark parser to read Markdown as a stream of events with
byte offsets. `Options {}` selects CommonMark. Enable `tables`,
`strikethrough`, `tasks`, `alerts` (GFM block quotes) and `math` independently.

```blood
let source = "**hello**"
let parser = cmark.Parser.new(source, cmark.Options {})
let words: u64 = 0
while parser.next() is .Some(item) {
    if item.event is .Text(text) {
        assert text.as_str(source) == "hello"
        assert item.span == cmark.Span { start: 2, end: 7 }
        words += 1
    }
}
assert words == 1
```

## Reading events

`Parser.new` borrows the source and parses the blocks. `next()` resolves
inlines as needed and returns one event at a time. You can stop and resume.
Start and end events both cover the whole container. Tight list paragraphs
have no start or end event. Table headers contain cells directly.

Offsets are half-open UTF-8 byte ranges. A payload's range can differ from
the event's range. For example, a code event includes its backticks but its
text excludes them. Keep the original source alive and unchanged while using
the parser or any retained `Text.Source`. `text.as_str(source)` lends the
source slice or a replacement owned by the event. Advancing the parser
doesn't invalidate earlier events.

## References

Read `parser.reference_definitions()` before pulling events and release the
borrow before advancing. The first definition of each case-insensitive label
wins. Definitions remain available in source order with their original
capitalization. A missing definition title is distinct from an empty one.

To resolve undefined references, use `next_with_broken_link_callback` with
the same resolver on every pull. A single pull can call it several times
before returning the first inline event. The resolver borrows the normalized
label for the call and returns `.Some((url, title))` with owned strings or
`.None`. Only successful callbacks yield an Unknown link type. A collapsed
reference consumes the trailing `[]` but excludes it from the reported range.

## Compatibility limits

- The reference expansion budget starts at the larger of 100,000 bytes and
  the source length. Each successful lookup or callback charges the URL and
  title lengths. The last link can exceed the budget. At zero, both lookups
  and callbacks stop.
- Bare destinations allow 33 nested parentheses. The 1,000-unit label
  limit counts non-ASCII bytes, escapes and whitespace but skips ordinary
  ASCII. Autolink schemes have 2–32 bytes and email domain labels at most 63.
- Tables synthesize at most 262,144 missing cells per table. Reaching the
  limit partway through a row can leave that row incomplete.
- Math switches to counting braces beyond depth 25. Context numbers wrap
  at eight bits. Code spans replace each CR and LF with a space.

Ported from [pulldown-cmark 0.13.6](../../third_party/pulldown-cmark/) and
the label folding of [UniCase 2.9.0](../../third_party/unicase/). See the
[parser license](LICENSE-pulldown-cmark) and [folding license](LICENSE-unicase).

## Timing

From the workspace root, run
`tools/limited --gb 4 --seconds 60 -- blood test pkg/cmark/bench.blood --release --show-output`.
The benchmark uses a test to read the vendored suite. It reports the fastest
of five parses for the suite and its double, then for each piece from
[the Rust benchmark](../../tools/recorder/cmark/speed.rs) repeated 20,000
and 40,000 times. Input preparation is outside the timed loop.
