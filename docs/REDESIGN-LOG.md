# Redesign log

One entry per phase of the 2.0 redesign. Work happens on the local branch `redesign/2.0`. Nothing is pushed, tagged or published without separate approval from the owner. A commit cannot contain its own hash, so each entry names its commits by subject and the next entry adds the hashes.

## Phase 0: Investigation

**Goal.** Establish facts before changing product code.

**Done**

- Read both repositories completely at the commits listed in [upstream facts](analysis/upstream-facts.md).
- Checked the hook interfaces, counters and settings paths of each agent against official pages or source code. Unconfirmed statements are marked.
- Wrote the [fusion matrix](analysis/fusion-matrix.md) and the [threat model](analysis/threat-model.md).
- Captured the interface of 1.0.1 with synthetic data. See [evidence](EVIDENCE.md).

**Decisions**

| Decision | Reason |
| --- | --- |
| Reimplement Toasty's ideas instead of copying code | Several behaviors conflict with the privacy and safety rules |
| Never read command lines, even for Node-hosted agents | They can contain prompts and secrets. Hooks name their agent instead. |
| Use Codex `hooks.json` and a separate Copilot user file | Neither replaces a setting that another program owns |
| Show Claude Code token deltas as unavailable by default | Its cache is not updated per task and reading transcripts is forbidden |
| Do not port click-to-focus | It simulates input and stores window handles |

**Files.** Analysis documents, capture tools, a synthetic profile generator and the reviewed image list. No product code.

**Security review**

- The capture tools use a new temporary profile with invented counters, override every data location and draw only the app's own window.
- Every committed picture was inspected. The PNG files contain no text metadata.
- Moving image hashes from `tools/review_sources.py` to `docs/reviewed-images.txt` keeps the same check and adds five tests for it.

**Findings outside the code**

- Programs built below a folder with an inherited Low integrity label cannot use the notification area. This affected local test runs until the build moved to another folder.
- The repository has no license file. The owner must choose one before other people can reuse the code.

**Limits.** No Mac is available locally. macOS pictures are pending.

**Commits.** `22a3476` test: add synthetic profiles and window capture tools. `2235e9d` docs: record upstream facts, fusion matrix and threat model.

## Phase 1: Baseline

**Goal.** Record how 1.0.1 behaves so that later claims can be checked.

**Done**

- Built and tested the unmodified code on Windows (WinUI and common controls) and Linux. Results and measurements are in the [baseline](analysis/baseline.md).
- Added a benchmark target, off by default, and a script that measures startup, idle CPU and memory of a running build.
- Completed the pictures with partial data, the last cards of the panel and the tray icon.

**Findings**

| Finding | Consequence |
| --- | --- |
| Reading the Claude Code cache takes quadratic time in the number of models | Replace the callback parser in phase 5 |
| Each refresh reads every source again and nothing refreshes by itself | Change detection and file events in phase 5 |
| Agent detection takes about 0.5 ms per PATH directory on Windows | Cache by directory in phase 5 |
| The app uses no CPU at rest | Live features must stay close to zero |

**Files.** `benchmarks/`, `tools/measure_app.py`, capture tools, one optional vcpkg feature and one CMake option. No product source changed.

**Security review**

- Address, undefined behavior and thread sanitizers report nothing in the existing tests.
- The binaries keep their hardening flags and import no function that starts a process or opens a connection. The first version of this check could not match any name. It was repeated with a positive control.
- The benchmark and the measuring script use new temporary directories and invented data.
- The new dependency, Google Benchmark, comes from the pinned vcpkg baseline and is not part of any package.

**Limits.** The keyboard test and macOS were not run locally. A cold file cache was not measured.

**Commits.** `f5df687` test: add latency benchmarks and an application measuring script. `b16ce0a` docs: record the 1.0.1 baseline.

## Phase 2: Architecture

**Goal.** Give the new parts a place and stop them from depending on each other.

**Done**

- Moved every source file into a layer and separated core types from file readers.
- Added typed agents and events, with stable keys for commands and storage.
- Added `tools/check_layers.py` with tests. It checks include direction and forbidden calls.
- Wrote the [architecture](ARCHITECTURE.md) and five decision records.

**Decisions**

| Decision | Record |
| --- | --- |
| One library, layers checked by a tool | [ADR 1](adr/0001-layers.md) |
| Separate `aum` console program | [ADR 2](adr/0002-separate-command.md) |
| Three honest results for token deltas | [ADR 3](adr/0003-honest-deltas.md) |
| No command lines for process identity | [ADR 4](adr/0004-process-identity.md) |
| The hook for a submitted prompt never opens its input | [ADR 5](adr/0005-hook-input.md) |

**Tests**

| Check | Result |
| --- | --- |
| Windows, WinUI and common controls | 35 of 35 each, WinUI desktop test passed |
| Linux g++ 13 and clang 18 | 33 of 33 each, GTK desktop test passed |
| Address, undefined behavior and thread sanitizers | 33 of 33, no report |
| Python | 22 of 22 |
| cppcheck | 7 style notes, no error or warning |
| Packages | Windows and Linux verified |

**Complexity.** Agent and event lookups are O(1) over fixed lists. No other cost changed.

**Security review**

- The checker found no forbidden call in the current source. Thirteen seeded calls are all detected.
- cppcheck could not parse a lambda in `static_assert` and skipped every file that included it. The check is now a plain function, so no file is skipped.

**Pictures.** No visible change was intended. New GTK pictures were compared with the baseline: the panel has no differing pixel and the windows differ only in the clock.

**Metrics.** WinUI executable 1,475,072 bytes, unchanged. Common controls 1,361,920 bytes, 512 fewer. GTK 295,216 bytes, 56 more.

**Limits.** The macOS source changed only its include paths and was not compiled.

**Commits.** `47b5463` refactor: sort the source into layers with enforced dependencies. `faea0de` docs: describe the architecture and its first decisions.

## Phase 3: C++23

**Goal.** Compile everything as C++23 and use only the features that help and exist on every platform.

**Done**

- All targets use C++23 without extensions. MSVC uses the stable `/std:c++23` when it exists.
- `tools/probe_cxx23.py` compiles and runs one program for each of 29 features. CI runs it before the build and treats warnings as errors.
- Moved shared code to `std::expected`, `contains`, `to_underlying`, `uz` and range algorithms.
- Recorded each feature, including the rejected ones, in the [feature matrix](analysis/cpp23-feature-matrix.md). See [ADR 6](adr/0006-cxx23.md).

**Tests.** Warnings were errors in every build of this table.

| Check | Result |
| --- | --- |
| Windows, MSVC 19.52, `/std:c++23` | WinUI and common controls: 35 of 35 each |
| Windows, MSVC 19.44, `/std:c++latest` | WinUI: 35 of 35, desktop test passed |
| Linux, g++ 14 | 33 of 33, desktop test passed |
| Linux, clang 19 with the GCC library | 33 of 33 |
| Linux, clang 18 with libc++, no interface | 33 of 33 |
| Address, undefined behavior and thread sanitizers | 33 of 33, no report |
| cppcheck | 2 style notes, down from 7 |
| Release gates, workflow lint | 9 of 9, no finding |
| Packages | Windows and Linux verified |

**Complexity.** No change. The range algorithms visit the same elements as the loops they replace.

**Security review**

- The file reader still validates the open handle and rejects the same inputs. It now returns its reason instead of an empty value.
- The database authorizer compares the same table and column names as before. Its tests for other tables, columns and views pass.
- `unreachable` and `assume` are not used, because a wrong assumption would turn bad input into undefined behavior.
- CI installs one more package, `g++-14`, from the Ubuntu archive. No new action or dependency.

**Pictures.** No visible change was intended. The WinUI panel and window, taken with the old and new build in the same session, differ only in the clock. The GTK panel has no differing pixel and its window differs only in the clock.

**Metrics.** Both builds were measured one after the other in the same session.

| Metric | 1.0.1 | C++23 |
| --- | --- | --- |
| WinUI: executable, median startup, private memory | 1,475,072 bytes, 137.9 ms, 74.9 MiB | 1,474,560 bytes, 124.0 ms, 76.2 MiB |
| Common controls | 1,362,432 bytes, 11.6 ms, 2.2 MiB | 1,361,408 bytes, 10.8 ms, 2.2 MiB |
| GTK | 295,160 bytes, 58.8 ms, 59.3 to 62.0 MiB | 289,776 bytes, 57.7 ms, 61.1 to 61.9 MiB |

These differences are within the spread between runs. The language change by itself does not make the app faster. The GTK size also reflects the change from g++ 13 to g++ 14.

**Limits.** No Mac is available, so Apple Clang has not compiled this phase.
