# skim

Red’s pickers use `Matcher.score` to rank rows and `Matcher.find` to highlight
matches. Both look for the pattern’s characters in order. An ASCII capital
in the pattern makes the whole search case-sensitive. Otherwise only ASCII
case differences are ignored.

```blood
let matcher = skim.Matcher.new()
assert matcher.score("src/editor.rs", "ed") == .Some(43)
assert matcher.score("Cargo.toml", "ed").is_none()

let highlights = skim.Matcher.new()
if highlights.find("src/editor.rs", "ed") is .Some(found) {
    assert found.positions == [4, 5]
}
```

Positions count Unicode characters from zero. Use one matcher per search
and keep the row order. Skim reuses matrix cells, so earlier rows can affect
scores for doubled letters. Scoring uses two rows and finding positions
keeps the full matrix, so their scores can differ.

Ported from the default `SkimMatcherV2` in
[fuzzy-matcher 0.3.7](../../third_party/fuzzy-matcher/) (`skim.rs` and
`util.rs`), by Jinzhou Zhang. See the [MIT license](LICENSE).

Run `tools/limited --gb 4 --seconds 60 -- blood --json bench pkg/skim --samples 7 --min-ms 1`.
Divide each `min_ns_per_iter` by 20,000 for the best time per row.
