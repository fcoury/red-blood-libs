# fields

Red uses `fields.list<Config>()` to suggest settings when someone misspells a
key. Derive `fields.Fields` on each settings table. No config value is needed.

```blood
namespace settings

@derive(fields.Fields)
priv struct Language {
    /// Columns per tab.
    @std.Json(rename: "tab-width")
    priv tabstop: Option<u64>
}

@derive(fields.Fields)
priv struct Config {
    priv languages: Map<str, Language>
    priv history: Vec<Language>
}

test "language settings" {
    let entries = fields.list<Config>()
    assert [e.path.clone() for e in entries] == [
        "languages", "languages.*", "languages.*.tab-width", "history"
    ]
    assert entries[2].description == "Columns per tab."
}
```

Entries follow declaration order, with each table immediately followed by its
children. Each description comes from the field’s `///` lines, joined with
newlines. Undocumented fields and wildcard entries have empty descriptions.

An `Option` adds no path segment. A `Map<str, T>` adds `*` for any key, even
when its values are scalars. A `Vec` has only its own entry. Numbers, booleans,
strings, refined types and enums with only unit variants are leaves.
Recursive settings and unsupported field types fail at compile time with
the field name.

Use `@std.Json` for file names, even when deriving only `fields.Fields`.
An explicit `rename` overrides `rename_all`. A distinct `alias` follows the
canonical name and its children. A flattened field or a transparent wrapper
adds no key of its own. Blood’s TOML package has no separate naming mark.
