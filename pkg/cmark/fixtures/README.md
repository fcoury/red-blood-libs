# What Rust red's Markdown parser does

`tools/recorder/record-crates cmark` writes `texts.jsonl` with pulldown-cmark 0.13.6. The code is in `tools/recorder/cmark`. It has 1,154 texts from the library's own tests, each with all of red's extensions and with one of the other sets that red uses, and 3,000 random ones.

| Field | Holds |
|---|---|
| `extensions` | Any of `tables`, `strikethrough`, `tasks`, `alerts` and `math` |
| `blocks` | The tree after the first pass, parents first: `[depth, start, end, name, details…]`. The names are those of `ItemBody` in `parse.rs`. |
| `events` | `[start, end, name, details…]`. `+` in front of the name opens something, `-` closes it. |
| `definitions` | The references that the text defines: `[start, end, name, destination, title]`, in their order in the text |
| `broken` | The links without a definition, in the order the callback was asked: `[start, end, kind, reference]`. The callback knows those that start with `c`, and says `found` and `a title`. |

Positions are bytes. A table's columns are `-`, `l`, `c` or `r`. `null` stands for something missing.

Most texts from the library's tests are examples from the [CommonMark](https://spec.commonmark.org/0.31.2/) and [GitHub Flavored Markdown](https://github.github.com/gfm/) specifications, by John MacFarlane and GitHub, under [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/).

`scanners.jsonl` has the answers of the small scanners in `scanners.rs` and `linklabel.rs` to 2,568 short texts, most of them random. `tools/recorder/cmark/scanners.rs` says what each field is. `tables.json` has everything that the scanners look up: the 2,125 entities, the ranges of punctuation, and how `unicase` folds each letter that it changes.
