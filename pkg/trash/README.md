# trash

Red uses `delete_all` for file tree deletions. On Linux it calls `list`,
matches each requested original path to its newest `time_deleted`, and
passes the selected items to `restore_all`. List order is unspecified.

This example uses a private temporary directory and a fixed UTC clock.
Both backends run on macOS and Linux so the FreeDesktop file operations
can be tested without a desktop session.

```blood
test "round trip in an isolated trash" {
    provide {
        std.sys.SystemFs, std.sys.SystemEnv, std.sys.Process.Test,
        std.sys.Clock.Fixed, trash.Unix
    } {
        let temp = std.r#test.TempDir.with_prefix("example")?
        defer std.r#test.TempDir.close_quiet(move temp)
        let folders = trash.Folders {
            home_trash: temp.join("Trash")?,
            mount_points: [],
            uid: 501
        }
        let file = temp.join("notes")?
        std.sys.write_text(file, "draft")?
        let path = std.path.OsPath.from_str(file)
        trash.delete_all(.Freedesktop(folders.clone()), [path.clone()])?

        let items = trash.list(folders)?
        assert items.len() == 1 && items[0].original_path() == path
        trash.restore_all(items)?
        assert std.sys.Fs.read_text(file)? == "draft"
    }
}
```

For Finder, pass `.Finder(program)` with the path to `osascript` and
provide the system process layer. Finder handles **Put Back**. The
program receives `-e` and a single AppleScript argument.

For FreeDesktop, supply the absolute home trash directory, absolute
mount points, and the current UID. The longest matching mount wins,
with `/` as the fallback. The injected `std.sys.Clock` supplies both
wall time and local zone offsets. Use the host filesystem with
`trash.Unix` and grant the dependency `allow_ffi: true`.

A batch can partially succeed. Parent resolution and duplicate restore
destinations are checked up front. A restore collision leaves the blocked
item and all later items in the trash. Show the error with `"$error"`.

The info file reserves the trash name exclusively and is written and
synced before the move. The package locks it while moving and checks
its identity on restore. Moves first try `renameat2(RENAME_NOREPLACE)`
on Linux or `renamex_np(RENAME_EXCL)` on macOS.

On file systems without exclusive rename, the package creates a hard
link before removing the source name. A symbolic link moves as a link,
even if its target is missing. For directories, the package reserves
the destination with an empty directory. The rename fails if another
writer has put anything inside it. Both methods refuse existing names
and attempt to undo the reservation if the move fails.

Cross-device moves still fail, as do moves of non-directories when
neither exclusive rename nor hard links are available. Copying and
then removing a live tree can discard concurrent changes.

Ported from [trash 5.2.6](../../third_party/trash/) by Artúr Barnabás
Kovács. See the [MIT license](LICENSE).
