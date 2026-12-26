# C++23 features

Measured on 2026-12-26 with `tools/probe_cxx23.py`. It compiles and runs one program per feature. **Used** means that the source contains it. macOS was not probed. Clang 18 with libc++ 18 stands in for it, and CI will run the probe on the real runners.

Two more toolchains were probed. MSVC 19.44 equals MSVC 19.52 except that it lacks `flat_map` and `start_lifetime_as`. Clang 19 with the GCC 14 library has `std::expected` and `generator`, and lacks `flat_map`, `bind_back`, `mdspan` and `start_lifetime_as`.

| Feature | MSVC 19.52 | g++ 13.3 | g++ 14 | clang 18, GCC library | clang 18, libc++ | Decision |
| --- | --- | --- | --- | --- | --- | --- |
| `std::expected` | Yes | Yes | Yes | **No** | Yes | **Used** for expected failures |
| `std::to_underlying` | Yes | Yes | Yes | Yes | Yes | **Used** in the catalogs |
| `contains` for strings | Yes | Yes | Yes | Yes | Yes | **Used** in input checks |
| `uz` literal | Yes | Yes | Yes | Yes | Yes | **Used** in index loops |
| Static call operator | Yes | Yes | Yes | Yes | Yes | For handle deleters in phase 4 |
| `std::byteswap` | Yes | Yes | Yes | Yes | Yes | Available for the event channel in phase 7 |
| `std::unreachable` | Yes | Yes | Yes | Yes | Yes | Not used. A wrong assumption becomes undefined behavior. Lookups return a safe value instead. |
| `[[assume]]` | Yes | Yes | Yes | Yes | Yes | Not used, for the same reason |
| `if consteval` | Yes | Yes | Yes | Yes | Yes | No case needs it |
| Deducing `this` | Yes | **No** | Yes | Yes | Yes | No duplicated accessors to merge |
| `operator[]` with several arguments, `mdspan` | Yes | Partly | Partly | Partly | Yes | No multidimensional data |
| `ranges::to` | Yes | **No** | Yes | Yes | Yes | Allowed |
| `views::zip`, `chunk_by`, `fold_left` | Yes | Yes | Yes | Yes | Yes | Allowed |
| `views::enumerate` | Yes | Yes | Yes | Yes | **No** | Not used. An index loop is portable. |
| `std::format` (C++20) | Yes | Yes | Yes | Yes | Yes | Allowed |
| `std::print` | Yes | **No** | Yes | Yes | Yes | For the console program only. With g++ 14 a one-line program grows from 14,472 to 104,752 bytes and compiles in 2.2 s instead of 0.1 s. |
| `out_ptr`, `inout_ptr` | Yes | **No** | Yes | Yes | **No** | Not used. SQLite needs its handle checked before ownership anyway. |
| `flat_map`, `flat_set` | Yes | **No** | **No** | **No** | **No** | Not used. The catalogs are arrays with O(1) access by index. |
| `move_only_function` | Yes | Yes | Yes | Yes | **No** | Not used until libc++ has it |
| `bind_back` | Yes | **No** | Yes | **No** | **No** | A lambda is clearer |
| `jthread`, `stop_token` (C++20) | Yes | Yes | Yes | Yes | Behind a flag | Phase 4 adds a tested fallback |
| `std::generator` | Yes | **No** | Yes | **No** | **No** | Not used |
| `std::stacktrace` | Yes | Yes | Yes | Yes | **No** | Not used. Traces can contain local paths. |
| `spanstream` | Yes | Yes | Yes | Yes | **No** | Not used |
| `start_lifetime_as` | Yes | **No** | **No** | **No** | **No** | Not used |
| `import std` | Needs a separate build of the module | Not shipped | Not shipped | Not shipped | Needs a separate build | Not used |

## Modules

g++ 14 does not install the source of the `std` module, so one build description cannot serve all platforms. The C++/WinRT and GTK headers are textual. Modules would add build steps without removing a header, so the layer check stays in `tools/check_layers.py`.

## Changes in the source

| Before | After | Reason |
| --- | --- | --- |
| `std::optional<std::string> readCacheFile` | `std::expected<std::string, Status>` | The reader states why it failed instead of the caller guessing |
| `find(...) != npos` | `contains(...)` | States the intent |
| Nested loops in command detection and column checks | `ranges::any_of`, `ranges::find` and `ranges::count` with projections | Removes flags and early exits. Clears the cppcheck notes. |
| `static_cast<std::size_t>` on enumerations | `std::to_underlying` | Keeps the underlying type |
