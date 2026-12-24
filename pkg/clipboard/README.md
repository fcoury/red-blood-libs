# clipboard

Red's native clipboard handles UTF-8 text. Call it outside the editor's main
loop. Reads may wait for another application, and a write can block while
the helper takes ownership.

Provide `std.sys.Host` and `clipboard.PasteboardSys` at the entry point.
This example reads the primary selection when requested and available,
falling back to the system clipboard on macOS.

```blood
pub fn paste(
    primary: bool
) -> Option<str> needs {
    clipboard.PasteboardSys, std.sys.Env, std.sys.Fs, std.sys.Process
} fails { clipboard.Error } {
    let board = clipboard.Clipboard.open()?
    defer clipboard.Clipboard.close(move board)
    if primary && board.primary_selection() == .ReadWrite {
        return board.read_primary()?
    }
    board.get_text()?
}
```

Use `board.set_text(text)?` for the system clipboard and
`board.copy_primary(text)?` for the Linux primary selection. On macOS both
primary operations fail. Keep the board open to reuse it across operations.

On macOS the first item offering plain text wins, even for an empty string.
No text item gives `.None`. A missing pasteboard or failed read gives
`clipboard.Error`.

On Linux, `open` checks display variables and executable paths. With
`WAYLAND_DISPLAY` set it prefers the pair `wl-copy` and `wl-paste`. If the
pair is unavailable or Wayland is absent, `DISPLAY` enables `xclip`, then
`xsel`. The first operation tests access to the display. Each command has
two seconds to transfer the text and exit. Its background child can keep
serving the selection.

The helpers receive text through stdin. The package preserves zero bytes
and line endings. Empty output or a recognized missing-text diagnostic
gives `.None`. Invalid UTF-8 and other helper failures give `clipboard.Error`.
The helper determines which formats it can convert to text.

Based on [arboard 3.6.1](../../third_party/arboard/) by the Arboard
contributors. See the [MIT license](LICENSE). The Linux implementation
uses desktop tools in place of arboard's direct display connection.

Run `tools/limited --gb 4 --seconds 60 -- blood test pkg/clipboard`.
Tests use temporary executables and private AppKit items. When the
pasteboard server is available they also use and release a uniquely named
board. They never open the general pasteboard.
