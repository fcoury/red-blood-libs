# embed

Embed a package's folders in one C translation unit per executable. This
replaces `include_dir!` in red's `src/assets.rs`. For the [example
package](../embed_check/), run these commands from the workspace root.

```sh
pkg/embed/make-embed -o pkg/embed_check/files.c files other
pkg/embed/make-embed --check -o pkg/embed_check/files.c files other
blood build --release embed_check.main
```

Put the output beside the consuming package's `package.blood`. The input
folders are relative to that package. Their names remain part of each
lookup path. Use UTF-8 names and regular files. Symlinks are rejected.

```blood
Package {
    name: "embed_check"
    deps: [Dep { name: "embed", allow_ffi: true }]
    ffi: Ffi { common: Link { c_sources: ["files.c"] } }
}
```

```blood
test "read a bundled file" {
    provide { embed.Data } {
        let index = embed.Index.open()?
        let cache = index.cache()
        let file = index.find("files/世界.txt").get()?
        let data = cache.read(file)
        assert data.text()? == "olá, 世界!\n"
        assert data.bytes().len() == data.text()?.len()
        assert index.list("files/nested")[0].path() == "files/nested/item"
    }
}
```

Opening the index copies the names. Lookup uses binary search. Listing
borrows all descendants in UTF-8 byte order. Use `list("")` for the root.

Blood 0.0.19 cannot return a borrowed slice of static data from an extern
service. Keep a cache with the index. The first read copies the file into
Blood storage and checks UTF-8 once. On success the string takes over that
buffer. On failure the decoder frees it, so the cache reads the original
bytes again and records `InvalidUtf8 { path, at }` with a zero-based byte
offset. Both accessors borrow from the cache. Finish using the views before
the next mutable cache read.

## Rebuilding

Run the generator after adding, editing, renaming or removing files.
Check in the generated C alongside the assets. `--check` exits 1 for a
missing or stale C file and writes nothing. Build and test from the
workspace root (the package root for a standalone package). Clang resolves
`.incbin` relative to the build directory.

Blood 0.0.19 reused the cached C object after an asset-only edit. Changing
just the SHA-256 in the C source produced a new object even with the old
timestamps and file sizes. Run `pkg/embed_check/check` to verify both
release builds against the files in a temporary workspace.
