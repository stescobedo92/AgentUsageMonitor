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

**Commits.** `b77d71a` build: require C++23 and probe the compiler for it. `0ca4109` refactor: use C++23 where it makes the readers clearer. `f12fcff` test: explain a capture that loses the panel. `b428478` docs: record the C++23 evidence and decision.

## Phase 4: ownership and failures

**Goal.** Give every resource one owner, and let no failure crash the app, freeze the interface or show a wrong number.

**Done**

- `platform/resource.h`, `worker.h`, `error.h` and `sqlite.h` hold the owners, the stoppable worker, the failure boundary and the database access. All handles in the readers and the four interfaces use them.
- Every callback from Win32, WinUI, GTK, D-Bus and AppKit handles its own failures.
- The Claude Code reader is now a streaming parser. It no longer builds a document or uses exceptions to stop.
- Closing the app stops a running query.

**Decisions.** [ADR 7](adr/0007-ownership-and-failures.md) and the [error handling policy](ERROR-HANDLING.md).

**Faults found and fixed**

| Fault in 1.0.1 | Found by |
| --- | --- |
| Running out of memory while checking a file ended the app on Windows. `std::filesystem::hard_link_count` allocates inside a `noexcept` function. | Failing each allocation |
| An exception could pass through GTK and Win32 frames. | Reading the code |
| The common-controls list stayed frozen after a failure. | Reading the code |
| One folder name with invalid Unicode hid all agents. | Independent review |
| A file replaced during the check was reported as unsafe instead of missing. | Independent review |

The review reported 11 points. All were corrected, including four tests that could not detect the fault in their name. Thirteen deliberate faults were then added to copies of the code, and a test failed for each one.

**Tests.** Warnings were errors in the normal builds.

| Check | Result |
| --- | --- |
| Windows, MSVC 19.52, WinUI and common controls | 60 of 60 each, WinUI desktop test passed |
| Windows, MSVC 19.44 | 60 of 60 |
| Windows, address sanitizer | 60 of 60, no report |
| Linux, g++ 14 | 55 of 55, desktop test passed |
| Linux, clang 19, and clang 18 with libc++ | 55 of 55 each |
| Linux, libc++ without `std::jthread` | 55 of 55 with the replacement worker |
| Address, undefined behavior and thread sanitizers | 55 of 55, no report |
| Old and new Claude Code reader on 1,674,767 generated files | No difference |
| clang-tidy | No finding in this repository's code, down from 120 |
| cppcheck | No finding, down from 2 |
| Python, release workflow, packages | 22 of 22, 9 of 9, Windows and Linux verified |

**Complexity.** The Claude Code reader went from O(models²) to O(n log n) in the file size. Other costs are unchanged.

| Claude Code, 7,000 models | 1.0.1 | Now |
| --- | --- | --- |
| Windows | 509 ms | 15.5 ms |
| Linux | 132 ms | 4.60 ms |

**Security review**

- The limits on size, depth, events and time are the same, and the comparison above checks them.
- Logs and messages contain only fixed texts, a category and a code. A test proves that a path in an exception is dropped.
- The database authorizer, the read-only flags and the disabled features are unchanged. Every security setting that fails stops the read.
- No new permission, file, network access or dependency.

**Pictures.** [Error states](EVIDENCE.md) on WinUI, common controls and GTK.

**Metrics**

Medians on an idle computer.

| Metric | 1.0.1 | Now |
| --- | --- | --- |
| WinUI size | 1,475,072 B | 1,489,920 B |
| WinUI startup | 124 to 128 ms | 116 to 118 ms |
| WinUI private memory | 75.9 to 77.2 MiB | 78.0 to 78.4 MiB |
| Common-controls size | 1,362,432 B | 1,373,184 B |
| Common-controls startup | 20.4 ms | 20.4 ms |
| Common-controls private memory | 2.2 to 2.3 MiB | 2.2 MiB |
| GTK size | 295,160 B | 300,632 B |
| GTK startup | 57 to 62 ms | 56 to 63 ms |
| GTK private memory | 50.4 to 53.3 MiB | 50.8 to 54.6 MiB |
| Codex, 1,000,000 rows, Windows and Linux | 549 and 120 ms | 516 and 116 ms |
| OpenCode, 100,000 rows, Windows and Linux | 82.0 and 24.1 ms | 77.0 and 26 ms |

Idle CPU stays at 0 ms on Windows. A first comparison showed the common-controls app starting 1.6 ms slower. A second one, which rotated the order of the builds, showed no difference. The WinUI app seemed to use 1 to 2 MiB more memory. Phase 5 repeated this comparison with a rotating order: 74.9 to 76.2 MiB for 1.0.1 and 75.1 to 76.1 MiB for this phase, so there is no difference.

**Limits**

- The macOS interface changed and has not been compiled. No Mac is available.
- The common-controls interface has no desktop test. The existing one looks for the WinUI panel and fails in the same way on 1.0.1. Planned for phase 10, when that interface changes.
- clang-tidy and cppcheck run locally. Phase 12 adds them to CI.

**Commits.** `d60d1ee` perf: read the Claude Code cache as a stream. `c2a211c` refactor: give every resource one owner and contain failures. `6729cce` build: add the clang-tidy configuration. `d0ae4c5` docs: explain ownership and failure handling.

## Phase 5: speed and complexity

**Goal.** Stop repeating work that gives the same result, notice changes without asking all the time, and hold every cost to a written limit.

**Done**

- The app updates by itself. One thread watches the counter files and reads only a source that changed.
- The interfaces change only the values that differ. They have no timer for results.
- Databases that no agent has open are read without locks, so the app leaves no helper files there.
- Release builds use link-time optimization, except on macOS.
- `benchmarks/budget.json` holds the limits and `tools/check_budget.py` checks them.

**Decisions.** [ADR 8](adr/0008-watch-and-verify.md) and the [complexity budget](analysis/complexity-budget.md).

**Faults found and fixed before the commit**

| Fault | Found by |
| --- | --- |
| A read without locks could accept a wrong total on file systems with one-second times. | Independent review, repeated on ext4 |
| Slow sources could stop the automatic update for a long time. | Independent review |
| The title of the common-controls panel stayed at "Refreshing…". | Independent review |
| A window could keep an old number after a failed update. | Reading the code |
| A new file with the number of a deleted one was not watched on Linux. | Tests |
| The list on Windows used a text after it was freed. | Address sanitizer |
| The first correction for constant writing stopped the kqueue version. It now uses two queues. | Tests with a compatibility library |
| Loading the numbers at startup used 5 MiB more. They now load when the app is first opened. | Measuring |

The review reported eight points and no loss of security. All were corrected. After the correction, 2,076 reads during constant writing on ext4 with one-second times gave no wrong total.

**Tests.** Warnings were errors in the normal builds.

| Check | Result |
| --- | --- |
| Windows, MSVC 19.52, WinUI and common controls | 86 of 86 each, WinUI desktop test passed |
| Windows, MSVC 19.44 | 86 of 86 |
| Windows, address sanitizer | 86 of 86, no report |
| Linux, g++ 14 | 80 of 80, desktop test passed |
| Linux, clang 19, and clang 18 with libc++, both workers | 80 of 80 each |
| Address, undefined behavior and thread sanitizers | 80 of 80, no report |
| kqueue version on Linux | 15 of 15, four runs at once |
| Deliberate faults | All noticed: 15 in the first round, 14 in the second, repeated on the final code |
| clang-tidy and cppcheck | No finding |
| Python, release workflow, packages | 26 of 26, 9 of 9, Windows and Linux verified |

**Complexity.** No operation grows faster than its budget. The highest measured exponent is 1.16, and checking an unchanged source takes the same time for 100 and 100,000 rows.

**Security review**

- Only the folders that directly contain a counter file are watched, never subfolders and never through a link. File names that Linux sends are dropped.
- Each check repeats the path checks before a remembered result is used again.
- The database authorizer, the limits and the read-only access are the same.
- The app writes nothing new and has no new permission, network access or dependency.

**Pictures.** [Automatic update and budget check](EVIDENCE.md).

**Metrics.** Both versions ran in rotating order in one session.

| Metric | 1.0.1 | Now |
| --- | --- | --- |
| Complete report, 100 rows, Windows and Linux | 36.6 and 0.255 ms | 9.52 and 0.194 ms |
| Check without a change, Windows and Linux | reads everything | 4.56 and 0.037 ms |
| WinUI size | 1,475,072 B | 1,447,936 B |
| WinUI startup | 117 to 126 ms | 121 to 127 ms |
| WinUI private memory | 75.9 to 77.1 MiB | 77.8 to 77.9 MiB |
| Common-controls size | 1,362,432 B | 1,327,104 B |
| Common-controls startup | 19.9 to 22.5 ms | 20.8 to 21.8 ms |
| Common-controls private memory | 2.2 MiB | 2.1 MiB |
| GTK size | 295,160 B | 236,720 B |
| GTK startup | 70 to 76 ms | 70 to 90 ms |
| GTK private memory | 60.0 to 61.7 MiB | 58.2 to 58.3 MiB |
| Processor time of an opened app in 30 s, WinUI and GTK | not measured | 0 ms |

**Limits**

- The first search for commands is not faster. It is 7% slower on Windows and 16% on Linux, and the next ones are 14 and 7 times faster.
- On Windows a change in an open database can take up to 30 seconds to appear.
- The Windows computer was up to 2.6 times slower in the evening than in the afternoon, for the same program. Some results are therefore close to their limit. The reason is not known.
- The app ended twice with code 0 while it was being measured with its panel open. The code ends only on **Exit**, or when its window closes without a notification icon, and somebody was using the computer at those times. In the next 42 starts, without input, it did not happen again. The cause is therefore probable, not proven. The measuring script now fails when the app ends early.
- The macOS version changed and has not been compiled.

**Commits.** `3ed0c76` feat: update by itself and read only what changed. `d4cd33a` build: optimize release builds across files. `49e4c27` test: hold the app to a performance budget. `4e54fb0` docs: record the automatic update and its evidence.

## Phase 6: running agents

**Goal.** Show which agents run now, since when and how sure that is, without reading anything private.

**Done**

- `process/` lists the programs on Windows, Linux and macOS and finds agents among them.
- Each agent has a level: confirmed, probable or not identified. The [install locations](analysis/install-locations.md) decide.
- Processes that started each other form one agent. A lookup finds the agent among the ancestors of a program. Phase 7 will use it as a hint.
- All four interfaces show **Live agents** first, with the running time and the process identifier.
- The search works only while a window is visible.
- Tests, desktop tests and pictures use copies of a harmless program that waits. No agent is started.

**Decisions.** [ADR 4](adr/0004-process-identity.md), refined, and [ADR 9](adr/0009-search-while-visible.md).

**Files.** `AgentUsageMonitor/process/`, `platform/environment.*`, `ui/live.*`, the four interfaces, tests, benchmarks, capture and measuring tools.

**Faults found and fixed before the commits**

| Fault | Found by |
| --- | --- |
| Any folder named `extensions` in the profile could make a program a confirmed agent. | Independent review, run on Linux |
| A program without a readable path was shown as probable. An impostor on macOS can remove its own file. | Independent review |
| Any Python script named `aider` was probable when Aider was installed. | Independent review, run |
| A program that replaced itself kept its old level. | Independent review, run |
| A container could have its own file with the path of an agent. The first correction compared only the mount namespaces and could be avoided. | Independent review, two rounds, both run |
| After the clock was set back, agents were missing on Windows. | Independent review |
| A very long path made a program disappear. | Independent review, run |
| The compact lists did not show the test mode note. | Independent review |
| A window that changed while the app ended could start the search again. | Independent review |
| A sure child process raised the level of its parent. | Reading the code |
| The measuring tool did not show the panel that it wanted to measure. | A new check in the tool |

The review reported 10 points in the first round and 6 in the second. Two stay as limits: macOS does not list the programs of other users, and a network folder that does not answer can delay the exit.

**Tests.** Warnings were errors in the normal builds.

| Check | Result |
| --- | --- |
| Windows, MSVC 19.52, WinUI and common controls | 121 of 121 each, WinUI desktop test passed |
| Windows, MSVC 19.44, and address sanitizer | 121 of 121 each, no report |
| Linux, g++ 14 | 117 of 117, desktop test passed |
| Linux, clang 19, and clang 18 with libc++, both workers | 117 of 117 each |
| Address and undefined behavior sanitizers | 117 of 117, no report |
| Thread sanitizer | 116 of 117, no report. The container test was skipped. |
| kqueue version on Linux | 15 of 15, four runs at once |
| Deliberate faults | 45 of 45 noticed. One more, only visible on Windows, was noticed there. |
| clang-tidy and cppcheck | No finding |
| Python, release workflow, packages | 27 of 27, 9 of 9, Windows and Linux verified |

The container test needs a system that lets users create namespaces. Elsewhere it is skipped.

**Complexity.** The search grows linearly: 0.012, 0.12 and 1.6 ms for 500, 5,000 and 50,000 programs on Windows.

**Security review**

- The app reads the name, identifiers and start time of all programs, and the path of those with the name of an agent or a name that says nothing. The [source scan](../tools/check_layers.py) rejects calls for command lines, environments, windows and memory. It now also rejects the rights for them.
- Windows needs only `PROCESS_QUERY_LIMITED_INFORMATION`. A refused program is shown as not identified and does not stop the search.
- Paths stay inside the engine. The interface gets fixed names, numbers and levels.
- Nothing is written, started, stopped or sent.

**Pictures.** [Live agents](EVIDENCE.md).

**Metrics.** Both versions ran in rotating order in one session.

| Metric | 1.0.1 | Now |
| --- | --- | --- |
| WinUI size | 1,475,072 B | 1,548,288 B |
| WinUI startup | 66 to 67 ms | 65 to 66 ms |
| WinUI private memory | 78.2 to 78.9 MiB | 77.6 to 79.5 MiB |
| Common-controls size | 1,362,432 B | 1,415,168 B |
| Common-controls startup | 10.5 to 11.2 ms | 10.8 to 11.1 ms |
| Common-controls private memory | 2.1 to 2.2 MiB | 2.1 MiB |
| GTK size | 295,160 B | 326,992 B |
| GTK startup | 51 to 52 ms | 52 to 53 ms |
| GTK private memory | 50.3 to 50.4 MiB | 50.6 to 54.1 MiB |
| Processor time per second, hidden | 0 ms | 0 ms |
| Processor time per second, visible: WinUI, common controls, GTK | not measured | 2.1, 2.3 and 0.5 ms |

**Limits**

- An agent that starts and ends between two searches is not shown.
- Gemini CLI and Aider run inside Node and Python. They are missing or not identified until hooks arrive in phase 7.
- The states waiting, finished and failed exist in the data, but nothing sets them before phase 7.
- The install locations come from documentation and package contents. No real agent was started to confirm them.
- The macOS version has not been compiled here and has no picture.

**Commits.** `b0eb333` feat: show which agents are running. `3bc46db` test: measure the search for running agents. `f4520a1` docs: record the running agents and their evidence.
