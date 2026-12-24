# Vimlet

Vimlet adds Vim editing to a Blood application. It interprets keys, tracks modes
and registers, and asks your editor to make changes. You keep your text, undo
history and UI.

This Blood port of vimlet 0.2.1 preserves its behavior.

```blood
test "change a word and repeat" {
    let host = vimlet_host.StringHost.new("one two three")
    let session = vimlet.Session.new()
    let state = vimlet.EditingState.default()
    host.keys(mut session, mut state, "cwhello<Esc>w.")
    assert host.text == "hello hello three"
    assert state.mode() == .Normal
}
```

`c` waits for a target. The first `w` completes `cw`. The host removes `one`,
then Vimlet enters Insert mode. Type `hello` and press Escape to finish.
The next `w` moves to `two`, where `.` repeats the whole change.

Run the [examples](../pkg/vimlet_host/guide_tests.blood) from the workspace
root with `blood test pkg/vimlet_host/guide_tests.blood`. They use
[StringHost](../pkg/vimlet_host/vimlet_host.blood), a small editor backed by
a `str`.

## Connect your editor

Add `vimlet` to `deps` in your `package.blood`, as in the
[example host manifest](../pkg/vimlet_host/package.blood). You only need
`vimlet_host` to use the example editor.

- Keep one `vimlet.EditingState` per editing surface. It remembers the mode,
  counts, pending operators and outstanding requests between keys.
- Share a `vimlet.Session` across surfaces that share registers, macros and
  the last change for dot repeat.
- Keep the document, cursor and Visual selection in your editor. Give each
  document a stable `DocumentVersion.id`. Increase `revision` on every content
  change, including undo and edits made outside Vimlet.

### Dispatch a key

Turn each event into a `vimlet.Key`. Use `vimlet.Input.key` for the built-in
bindings. Pass a fresh `vimlet.DocumentView<T, G>` to each call to
`Session.handle` or `Session.resume`. It borrows the text source `T` and can
borrow display geometry `G`. For plain text, `DocumentView.new` takes the
text, version and cursor. Include any selection and opaque spans as
[StringHost.view](../pkg/vimlet_host/vimlet_host.blood) does.

The host changes `red` to `green` and moves to `blue`. The loop handles
just the `.` key. Each call to `resume` can ask for another edit.

```blood
test "finish every operation from one key" {
    let host = vimlet_host.StringHost.new("red blue")
    let session = vimlet.Session.new()
    let state = vimlet.EditingState.default()
    host.keys(mut session, mut state, "cwgreen<Esc>w")

    let input = vimlet.Input.key(.Char(std.text.Char('.')))
    let first = session.handle(mut state, move input, host.view())
    loop (step: vimlet.Step = move first) {
        match move step {
            .HostOperation(operation) => {
                let result = host.execute(move operation)
                continue(session.resume(mut state, move result, host.view()))
            }
            done => {
                assert done == .Consumed
                break
            }
        }
    }
    assert host.text == "green green"
    assert host.undo_groups == 2
}
```

`handle` and `resume` both return a `vimlet.Step`. In a full event loop,
handle all six cases.

| Step | What to do |
| --- | --- |
| `HostOperation` | Apply or reject the request. Call `resume` on the same surface and process its next step. |
| `AwaitingInput` | Keep the prefix and wait for the next key. |
| `Consumed` | Finish this key. Read `state.mode()` to update the UI. |
| `Unhandled` | Offer the original key to application shortcuts. |
| `Replay` | Send the recorded input through your usual keymap. |
| `Error` | Report the error. The command failed. |

Queue later keys while a request is outstanding, even during a search prompt.
Sending another key early gives `AwaitingHost`.

### Apply a request

`ByteOffset.value` counts UTF-8 bytes from zero. Cursors and selection
endpoints must lie on grapheme boundaries. EOF is valid. Edit ranges exclude
their end. Visual selections include both endpoints and can run backwards.
Preserve their `shape`.

Replace `host.execute` with your own editor code. For each `HostOperation`,
follow these steps.

1. Check `operation.is_current(host.version)` just before applying a request
   or accepting a target. Check again after any wait. If the revision is stale,
   leave the text alone and return `HostOutcome.Rejected`. Reject unsupported
   or cancelled requests too.
2. For `OperationKind.Edit`, save the removed text. All replacements refer to
   the original revision. Apply them from end to start when editing in place.
   Update the cursor and selection. Advance the revision if the text changed.
3. Return `HostOutcome.Applied` with the actual `AppliedEdit` values in
   original document order. Keep ranges disjoint. Report what your editor
   removed and inserted after any filtering. Registers and dot depend on it.
   Set `changed` only for content changes. For `Move`, update the cursor and
   selection and acknowledge with empty edits and `changed: false`.
4. In `HostResult`, copy the request's `id` to `operation` and `expected` to
   `before`, even on rejection. Set `after`, `cursor` and `selection` to match
   the fresh view. Pass both the result and the view to `resume`.

For `UnexpectedResult`, check the operation ID and outcome kind. For
`StaleResult`, compare the result with the view and check that content changes
advanced the revision. For `InvalidDocument`, check byte boundaries, opaque
spans and resolved ranges.

### Group undo and provide services

Follow the `Transaction` on each edit, even one with no replacements.
`Atomic` stands alone. `Begin`, `Continue` and `End` group edits so one undo
reverts all of `cwhello<Esc>`. `BreakInsert` closes the group and keeps the
insertion point.

| Other requests | What your editor supplies |
| --- | --- |
| `History` | Undo, redo or line undo. Report the resulting version and cursor as usual. |
| `Resolve` | Find a search match, mark, syntax target or display range. Return `HostOutcome.Target` without changing the document. |
| `Transform` | Apply your indentation, comment or formatting rules to the ranges. |
| `Host` | Run an application command by its stable numeric ID. |

### Switch documents

Finish an active Insert or Replace group with Escape and acknowledge its
operations. Then call `Session.lifecycle` with `SwitchDocument`. Discard any
late results for the old document without calling `resume`.
Use `CancelPending` to clear a prefix or cancel outstanding work while keeping
the mode. Use `LeaveMode` to return to Normal. These calls leave host undo
history alone.

## Recipes

### Map a key

Check `state.binding_context()` before each key. Change the binding and keep
the original key for macro recording. Here `L` moves right in Normal mode
and can also complete an operator. A count of zero means no explicit count.

```blood
test "map L to move right even after d" {
    let host = vimlet_host.StringHost.new("abc")
    let session = vimlet.Session.new()
    let state = vimlet.EditingState.default()
    host.keys(mut session, mut state, "d")

    let input = vimlet.Input.key(.Char(std.text.Char('L')))
    if input.key is .Char('L') && (state.binding_context() is .Normal | .OperatorPending) {
        input.binding = .Command(vimlet.Command.new(.Move(.Right), 0))
    }
    let step = session.handle(mut state, move input, host.view())
    assert host.drive(mut session, mut state, move step) == .Consumed
    assert host.text == "bc"
}
```

Leave a `Literal` suffix alone so `fL` still finds the letter L.
Use `Binding.Host` for a command that needs acknowledgement or
`Binding.Unhandled` for an application shortcut.

### Record and play a macro

`qa` starts recording into register a. The next `q` stops recording.
`2@a` runs the recorded deletion twice in one undo group.

```blood
test "undo a counted macro in one step" {
    let host = vimlet_host.StringHost.new("one two three four")
    let session = vimlet.Session.new()
    let state = vimlet.EditingState.default()
    host.keys(mut session, mut state, "qadwq2@a")
    assert host.text == "four"
    host.keys(mut session, mut state, "u")
    assert host.text == "two three four"
}
```

For `Step.Replay`, apply the current keymap to the supplied input. Keep
`InputOrigin.Macro`. Rebuilding it with `Input.key` would mark it as typed.
After `Consumed` or `AwaitingInput`, call `session.next_macro_input(state, host.version)`
if `session.is_playing()`. Process that step in the same loop so nested
macros use no extra call frames. Pause for outstanding host work.

Use `Session.with_limits` to bound recording length, nesting and replayed keys.
Report limit errors. Call `session.cancel_playback()` on interruption and
cancel any outstanding request with `CancelPending`.

### Repeat a search with dot

For `d/`, Vimlet sends a `TargetRequest.Search`. Prompt for the query and
find the match in the requested revision. Pass its byte position to
`MotionResolver.exclusive_range` to get Vim's endpoint and linewise rules.

To let dot repeat the deletion, return `HostOutcome.RememberedTarget` with
the range and a replay request. Save the query under a stable ID. The
[search test](../pkg/vimlet_host/operation_tests.blood) uses
`TargetRequest.Syntax` to carry that ID. When it comes back, run the saved
query from the new cursor, even if the user has since searched for something else.

### Start a new draft

A composer can start in Insert mode and disable modes it cannot display.
Check `state.owns_escape()` before using Escape to dismiss the composer.

```blood
test "start a fresh draft in Insert mode" {
    let session = vimlet.Session.new()
    let state = vimlet.EditingState.new(.Insert, vimlet.Capabilities {
        replace: false, visual: true, visual_block: false
    })
    let host = vimlet_host.StringHost.new("")
    host.keys(mut session, mut state, "Hi<Esc>")
    assert state.mode() == .Normal

    host = vimlet_host.StringHost.new("")
    host.version.id = 2
    session.lifecycle(mut state, .NewDraft)
    assert state.mode() == .Insert
    assert session.has_last_change()
    host.keys(mut session, mut state, "OK")
    assert host.text == "OK"
}
```

Give each draft a new document ID and reset the host cursor and selection.
`NewDraft` and `ReplaceDraft` clear pending work and enter Insert mode.
Registers and the last successful change survive.

To treat an attachment as one motion unit, include its `TextRange` in
`DocumentView.opaque`. Keep spans sorted, nonempty, disjoint and on grapheme
boundaries. Recompute them after edits.

### Find a text object without a session

Use `MotionResolver` directly. On the space after `hello`, Vim's `aw` includes
the space and the following word.

```blood
test "find a word from the preceding space" {
    let text = "hello world"
    let resolver = vimlet.MotionResolver.new(text, vimlet.ByteOffset { value: 5 })
    let .Some(object) = resolver.text_object(.Around, .Word, 1) else { fail NotFound {} }
    let range = object.ranges[0]
    assert text[range.start.value..range.end.value] == " world"
}
```

### Use your own buffer and display widths

`str` implements `vimlet.TextSource`. For another buffer, implement
`len_bytes` and `chunk_at`. Return the borrowed chunk containing the requested
byte and its absolute start offset. At EOF return the final chunk. For empty
text return an empty chunk at zero. Cover the text without gaps or overlaps.
Split chunks only at Unicode scalar boundaries.

The default geometry uses terminal cells and eight-column tabs. With a
four-column tab stop, the `x` below starts at byte 3 and display column 4.

```blood
test "distinguish bytes from display columns" {
    let text = "é\tx"
    let version = vimlet.DocumentVersion { id: 1, revision: 0 }
    let cursor = vimlet.ByteOffset { value: 0 }
    let geometry = vimlet.TerminalGeometry { tabstop: 4 }
    let document = vimlet.DocumentView.with_geometry(text, version, cursor, geometry)
    let resolver = vimlet.MotionResolver.from_view(document)
    let .Some(target) = resolver.resolve(.Right, 1) else { fail NotFound {} }
    assert target.position.value == 2
    assert resolver.column(3) == 4
}
```

For other layouts, implement `vimlet.Geometry.width`. It receives one
grapheme or a whole opaque span and its starting column. For
`TargetRequest.Block`, project the rectangle onto the lines as byte ranges.
`MotionResolver.block_range` can do this with your geometry.
