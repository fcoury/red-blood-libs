# Terminal I/O for red

`tty` reads Unix terminal events and builds ANSI output in a byte buffer.
Keys, mouse events, paste, focus, appearance and window resizes reach the
editor. The reader keeps terminal replies separate for keyboard queries.
The [parser](input.blood) also accepts recorded bytes and a caller-supplied
clock without opening a terminal.

## Reading and waking

Open one `tty.Reader` per process. It borrows terminal stdin or opens
`/dev/tty` if stdin is redirected. The reader owns the SIGWINCH watch and
wake pipe. A single wait covers both pipes, input and the next deadline,
including the short timeout for a lone Escape.

Use `poll` before `read` in a worker-driven loop. A true result guarantees an
event is ready. False can mean a wake or a timeout. A blocking `read` waits
for an event and saves any wake for the next poll.

This example stops on a key or worker completion. The caller supplies
`std.sys.Host`, `std.os.Libc`, `tty.WakeSys` and `std.tasks.PoolTasks`.

```blood
priv fn until_finished(
    mut reader: tty.Reader
) needs { tty.InputServices, tty.WakeSys, std.tasks.Tasks } fails { std.sys.IoError } {
    let waker = reader.waker()
    let finished = std.sync.Atomic.new(false)
    let result = scope {
        let worker = fork {
            // Do work and publish the result before waking the reader.
            finished.store(true, .Release)
            waker.wake()
        }
        let events = try {
            while !finished.load(.Acquire) {
                if reader.poll(std.u64.MAX)? {
                    let event = reader.read()?
                    if event is .Key(_) { break }
                }
            }
        }
        std.tasks.Task.join_ok(move worker)
        move events
    }
    tty.Waker.release(move waker)
    (move result)?
}
```

Workers can borrow the same waker or take their own handle with `share()`.
Several wakes can count as one. Check the result queue on every turn and
drain all published work. A handle left over after close cannot wake a new
reader.

## Restoring the terminal

Provide `std.os.ExitCleanup` and call `reader.register_cleanup()?` **before**
`reader.enable_raw_mode()?`. Blood traps skip deferred actions. The runtime
saves the original terminal settings and the escape sequences for crash
cleanup. Set `reader.set_keyboard_reset(.Kitty)` or `.Xterm` when starting
that keyboard mode. Set it back to `.None` before stopping the mode.

On normal exit, undo the enabled display modes, disable raw mode, clear
cleanup after successful restoration and call `tty.Reader.close(move reader)`.
Arrange to close the reader even if setup or the event loop fails. Closing
alone does not restore raw mode.

## Sources

The event types, parser, terminal modes and output follow red’s modified
`vendor/crossterm` 0.27 ([MIT licence](LICENSE-crossterm)). Crash cleanup
follows red’s `src/main.rs` and `src/keyboard.rs`. Blood 0.0.19 supplies the
Unix wait and the generation-checked `blood_term_wake` binding used by its
own terminal package. [tools/check-tty](../../tools/check-tty) compares PTY
scenarios with the Rust recordings and measures wake latency and idle waits.
