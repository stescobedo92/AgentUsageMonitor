# Ownership and error handling

The reasons are in [ADR 7](adr/0007-ownership-and-failures.md).

## Which mechanism to use

| Situation | Use | Example |
| --- | --- | --- |
| Expected: a file is missing, locked, unsafe or malformed | `std::expected` or `Status` | `readCacheFile`, `sqlite::step` |
| Unexpected: no memory, no thread, a broken system call | Exception | `std::bad_alloc`, `std::system_error` |
| A failure with a text of this app | `Error` with a fixed text | `Error("An interface resource is missing")` |
| Code that a system library calls | `contain(where, work, recover)` | Window procedures, GTK signals, D-Bus replies, timers |
| A step that must be undone | `ScopeExit`, and `dismiss()` after success | Redrawing the list again |

Exceptions are never used to leave a loop or to report bad input. The JSON reader stops the parser with a return value.

## Rules

- Wrap a handle in `Unique` on the line that creates it. Only `platform/resource.h` and the `handles.h` files name release functions.
- Destructors, moves and `reset` never throw. A moved-from owner is empty and can be reused.
- Catch by `const&`. `catch (...)` belongs only in `contain`, `logFailure`, `describe` and at the end of a worker.
- Never put a path, a file name, input or a parser message in an `Error` or in a text for people. `describe` drops the text of foreign exceptions for the same reason and prints only their category and code.
- A message for people says what happened and what to do, for example "Unable to finish reading local data. Try refreshing."
- After a failure the interface must be usable: buttons enabled, timers stopped, drawing on.

## Guarantees

| Function | If it fails | Throws |
| --- | --- | --- |
| `Unique`, `ScopeExit`, `contain`, `logFailure` | Cannot fail | Never |
| `usablePath`, `sourceStatus` | Reports an unsafe source | `std::bad_alloc` |
| `readCacheFile`, `sqlite::openForeign`, `prepare`, `step` | Returns the reason, nothing stays open | `std::bad_alloc` |
| `readClaude`, `readCodex`, `readOpenCode`, `readUsage` | Returns a `Status` and no numbers | `std::bad_alloc` |
| `detectAgents`, `buildReport` | No partial value leaves the function | `std::bad_alloc` |
| `Collector::read` | No partial value leaves the function, and the next call works | `std::bad_alloc` |
| `Watcher::watch`, `Watcher::wait` | The files are still checked from time to time | `std::system_error`, `std::bad_alloc` |
| `Updates::request` | Returns false when no thread can start | `std::bad_alloc` |
| `Updates::take` | A failed report becomes a message | `std::bad_alloc` |
| `Updates::stop` | Cannot fail, but waits for a blocked file operation | Never |
| `displayList` | Basic: the list may be incomplete but works | `std::bad_alloc` |

## How it is checked

- `tests/fault_test.cpp` fails each memory allocation in turn, in C++ and in SQLite, while reading, collecting again, building a report and filling the Windows list. Each source must give its full answer or none, and nothing may leave memory or a handle behind.
- `tests/platform_test.cpp` covers owners, both workers and error texts. `tests/updates_test.cpp` covers failed reads on the background thread.
- After changing a failure path, break it on purpose in a copy and check that a test fails.
- The address, undefined behavior and thread sanitizers run all tests on Linux, without the GTK interface. The MSVC address sanitizer runs them on Windows.
- `.clang-tidy` treats every finding as an error and states why each disabled check is off.

```sh
clang-tidy -p <build folder> --quiet AgentUsageMonitor/collectors/claude.cpp
```

One exception: `winui.cpp` needs `--checks=-clang-analyzer-core.CallAndMessage`. The check reports 12 null pointers inside the headers that C++/WinRT generates. All 12 have the same cause: the headers read the interface pointer through a cast that the analyzer cannot follow. No report is in this repository's code.

`list.cpp` has the only suppression in the code. The list control takes a non-const pointer that it does not write to.
