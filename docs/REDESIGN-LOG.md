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
