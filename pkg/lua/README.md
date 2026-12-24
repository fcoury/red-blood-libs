# lua

Red runs plugin text in a fresh environment with selected base functions and
the math, table, string and UTF-8 libraries. Use globals only for trusted SDK
code. Here the SDK gives the plugin one function that yields a question.

```blood
test "host asks and answers without exposing globals" {
    provide { lua.Vm } {
        let state = lua.State.open(lua.Limits {})?
        defer lua.State.close(move state)
        let env = state.base_environment()?
        let globals = state.globals()?
        let bind = state.load("local env = ...; env.ask = coroutine.yield", "@sdk", globals)?
        let _ = state.call(bind, [.Table(env)])?
        state.release(bind)?
        state.release(globals)?

        let chunk = state.load("return ask('column') + 1", "@plugin.lua", env)?
        state.begin_turn()?
        let first = state.start(chunk, [])?
        let .Waiting { thread, values, .. } = first else { assert false; return }
        assert values.len() == 1 && values[0] is .Data(.String("column"))
        let answer = state.resume(thread, [.Data(.Int(41))])?
        let .Finished(results) = answer else { assert false; return }
        assert results.len() == 1 && results[0] is .Data(.Int(42))
        state.release(chunk)?
        state.release(env)?
    }
}
```

Open, use and close each state on the same thread. A waiting turn owns a
suspension. A matching resume consumes it even if the script fails. Release it to abandon
the script. Tables, functions and other rooted results each need a release.
Copying a handle shares its lifetime. Use `retain` for an independent root.
Closing the state releases everything still live.

Install `red.array` and `red.json` with `state.install_data(red)`.
An unmarked empty table is a record. The array marker preserves empty lists
and `red.json.null` preserves null entries.

## Loading plugin modules

Install `require` separately in each environment. It already knows `red`.
Start the plugin in a coroutine and answer each module request with text
and a chunk name. The host validates names and finds and reads the files.

```blood
test "host supplies a plugin module" {
    provide { lua.Vm } {
        let state = lua.State.open(lua.Limits {})?
        defer lua.State.close(move state)
        let env = state.base_environment()?
        let red = state.create_table()?
        let gate = state.install_require(env, red)?
        let plugin = state.load("return require('config').width", "@plugin.lua", env)?

        state.begin_turn()?
        let turn = state.start(plugin, [])?
        while turn is .Waiting { thread, module: .Some(name), .. } {
            turn = if name == "config" {
                state.resume_module(thread, "return {width = 80}", "@config.lua")?
            } else {
                state.resume_module_error(thread, "unknown module $name")?
            }
        }
        let .Finished(values) = turn else { assert false; return }
        assert values.len() == 1 && values[0] is .Data(.Int(80))
        state.close_module_loading(gate)?
        state.release(gate)?
    }
}
```

A module may request another module or yield an ordinary question. Use
`resume` when `module` is `.None`. A mismatched resume leaves the suspension
live. All immediate replies share the instruction budget. At most 32 imports
may be in progress per environment. A failed import can be retried.

Keep the gate private and close it when plugin loading finishes. Cached
values remain available. `State.call` and Lua callbacks such as a
`table.sort` comparator or a `string.gsub` replacement cannot load new
modules because they cannot yield to the host.

## Limits

- The default Lua heap ceiling is 64 MiB after opening the libraries. A memory
  limit of zero disables that ceiling. Host buffers are outside the Lua heap.
- Every 500 Lua instructions the hook checks whether the previous count
  reached 2,000,000. Call `begin_turn` when starting a new host turn.
  Immediate resumes share the budget. Work inside C functions, including
  Lua pattern matching, can run longer than the instruction limit suggests.
- Filetype rules use 1 MiB and 50,000 instructions.
- Each data read has a separate 64 MiB allowance, charging 88 bytes per
  visited value plus string and key bytes. Shared subtrees count each time.
  Cycles, more than 64 nested tables, sparse or mixed arrays, non-text
  record keys, invalid UTF-8 and non-finite numbers are refused.
- JSON accepts up to 127 nested containers. Incoming bridge packets allow
  256 nested tables. Chunk loading accepts text only.

## Checks

Run `pkg/lua/check-memory` from the workspace root for the C boundary tests
under AddressSanitizer and UndefinedBehaviorSanitizer. The allocator fails
at successive calls, both once and through Lua’s emergency retry.

Run `tools/limited --gb 4 --seconds 60 -- blood test pkg/lua/bench.blood --release --show-output`
for the best time per operation over ten rounds. The test drives Blood’s
`std.perf.Bencher` because `blood bench` cannot provide the VM service.

The bridge replaces mlua in red’s `src/plugin/lua`. The unmodified
[Lua 5.5.1 sources](vendor/) are © 1994–2026 Lua.org, PUC-Rio, under the
[MIT license](vendor/lua.h) printed at the end of the header.
