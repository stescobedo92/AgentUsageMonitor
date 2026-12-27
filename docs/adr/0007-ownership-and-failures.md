# 7. One owner per resource and one failure boundary

**Status.** Accepted, 2026-12-26.

**Context.** The code mixed several ways to release handles. GTK and Win32 callbacks could let an exception pass into C code, which is undefined behavior. The WinUI message handler caught only WinRT errors, so running out of memory ended the app. The common-controls list stayed frozen after a failure. Closing the app waited for a running read.

**Decision**

- Every system resource has one owner of type `Unique<Traits>`. It is move-only, and a moved-from owner is empty. No other code calls a release function.
- `ScopeExit` undoes a step when a later one fails.
- Workers are `std::jthread` or, where the library lacks it, a small replacement tested with the same cases. Destroying a worker asks it to stop and waits.
- Expected results such as a missing or locked file are returned as `std::expected` or `Status`. Exceptions mean that memory or the system failed.
- System codes keep their meaning in `std::error_code` with a category for Win32, HRESULT and SQLite.
- Every function that a system library calls runs its work inside `contain`. It logs a safe description, restores the interface and never lets an exception out.

The [error handling policy](../ERROR-HANDLING.md) has the details.

**Alternatives**

- *`std::unique_ptr` with a custom deleter.* It fits pointers but not descriptors, whose empty value is -1, or timer numbers.
- *`std::out_ptr` and `std::inout_ptr`.* The few functions with an output parameter are already inside one factory each.
- *A library such as WIL.* It covers Windows only and adds a dependency for about 40 lines.
- *Error codes everywhere.* Allocation can fail in any string operation, so a boundary is needed anyway.

**Shared ownership** is used in two places, each because a callback can outlive its creator: the stop flag of the replacement worker, and the tray registration on Linux, whose pending D-Bus replies hold weak references.

**Consequences.** Closing the app now interrupts a database query within 1,000 SQLite steps. It still cannot interrupt a file operation that the system has blocked.
