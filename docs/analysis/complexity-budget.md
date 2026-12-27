# Complexity budget

Each operation that grows with its input has a limit for its growth and a limit in time. `n` is the size of the input in the row.

## Growth

| Operation | Budget | How it is met | Checked by |
| --- | --- | --- | --- |
| Check a source that did not change | O(1) per source | File state and, for databases, the counters in two headers. No parsing. | `unchangedSources`: 1,000 times more rows, same time |
| Search the commands again | O(folders) | One metadata call per folder that did not change. Permissions of commands found are checked again. | `detectionUnchanged` |
| Search the commands for the first time | O(folders × names) | The names are a fixed list. Repeated folders are removed with a set. | `detectionDirectories` |
| Codex and OpenCode totals | O(rows) | One pass in one read transaction, 3-second limit | `codexRows`, `openCodeRows` |
| Claude Code cache | O(n log n) in the file size | One pass without building the document. Limits: 4 MiB, 32 levels, 100,000 events. | `claudeModels` |
| Update a window | O(rows) | Compares each row once with the same row of the last report and changes only different values | `NativeList.UpdateChangesOnlyDifferentCells` |
| Agent by number | O(1) | Index in a constant table | |
| Watch the files | O(files) per check, constant memory | One watch per folder and file. A replaced folder gives back its old watch. | `FileEvents` |
| Agent by executable name | O(log names) | Search in a sorted constant table | `AgentNames` |
| Programs that run | O(P), at most 50,000 | One pass over the list of the system | `RealPrograms` |
| Find agents in P programs | O(P + A log A) for A agents | One pass. Only the agents are indexed and sorted. | `AgentFinder`, benchmark `agentSearch` |
| Location of a program | O(rules + folders), once per path while it runs | Constant rules, then a map of paths that are in use | `InstallLocations`, `AgentFinder` |
| Parent chain | O(depth), at most 32 | An older parent is required, which excludes cycles | `AgentFinder` |

These parts arrive in later phases with these budgets:

| Operation | Budget | Phase |
| --- | --- | --- |
| Edit a hook configuration | O(n), one parse and one atomic write | 7 |
| Token delta and adding an event to memory | O(1) | 9 |
| History of a time range | O(log n + k) with an index, k results | 9 |

**Audit for quadratic work.** Detection × sources is a constant table of six agents. Rows × agents is one pass over nested lists. Search folders × earlier folders was a linear search for duplicates and is now a set. The only quadratic path of 1.0.1, the Claude Code parser, went away in phase 4. Processes × names is one search in a sorted table per process. Events × history does not exist yet.

## Work while idle

The app waits for file events. It also checks by itself, because Windows does not report a file that stays open. The check starts 2 seconds after a change and the pause doubles up to 30 seconds. The search for running agents works only while a window is visible, every 2 to 6 seconds. See [ADR 9](../adr/0009-search-while-visible.md). After a check the app rests 50 times the processor time that the check used, which limits automatic work to about 2% of one processor. The rest is never longer than 30 seconds, so sources that need more than 0.6 seconds of processor time can use more. An app that has not been opened since its start does not check at all.

A check still allocates memory for paths and texts. It runs at most once per second and usually every 30 seconds, so reusing these buffers would save nothing that can be measured.

## Limits in numbers

`benchmarks/budget.json` holds the limits. `tools/check_budget.py` runs the benchmarks, compares them with the limits, calculates the growth of each operation and fails if one limit is exceeded:

```sh
python tools/measure_app.py <executable> --open > app.json
python tools/check_budget.py <usage_benchmark> --app app.json --interface winui
```

Run both on an idle computer, one after the other. The measuring script fails if the app ends early.

Results of 2026-12-26 on the [reference computer](baseline.md). Times are medians.

| Budget | Windows | Limit | Linux | Limit |
| --- | --- | --- | --- | --- |
| Check unchanged sources, 100,000 rows | 5.22 ms | 6 ms | 0.036 ms | 0.3 ms |
| Search the commands again, 50 folders | 1.77 ms | 2.5 ms | 0.023 ms | 0.3 ms |
| First search, 50 folders | 29 ms | 35 ms | 0.168 ms | 1.5 ms |
| Complete report, 100 rows | 10.4 ms | 12 ms | 0.165 ms | 0.6 ms |
| Complete report, 100,000 rows | 126 ms | 200 ms | 40.1 ms | 120 ms |
| Codex, 1,000,000 rows | 554 ms | 1,600 ms | 114 ms | 360 ms |
| OpenCode, 100,000 rows | 81.6 ms | 240 ms | 25.7 ms | 80 ms |
| Claude Code at the 4 MiB limit, 7,000 models | 16.8 ms | 45 ms | 6.05 ms | 18 ms |
| Find the running agents, 613 and 303 programs | 8.94 ms | 70 ms | 0.60 ms | 5 ms |
| The same without the system's list, 5,000 programs | 0.113 ms | 0.8 ms | 0.105 ms | 0.4 ms |
| Growth exponent, highest of seven operations | 1.16 | 1.5 | 1.03 | 1.5 |
| Growth exponent of checking unchanged sources | 0.00 | 0.2 | -0.02 | 0.2 |

| Opened app | WinUI | Limit | GTK | Limit |
| --- | --- | --- | --- | --- |
| Executable | 1,548,288 B | 2,500,000 B | 326,992 B | 1,000,000 B |
| Startup | 65 ms | 360 ms | 52 ms | 180 ms |
| Private memory | 101.6 MiB | 110 MiB | 60.4 MiB | 90 MiB |
| Processor time per second, hidden | 0 ms | 1 ms | 0 ms | 1 ms |
| Processor time per second, visible | 2.1 ms | 10 ms | 0.5 ms | 5 ms |

This table and the two rows about running agents come from phase 6. In phase 5 the measuring tool did not answer as a tray while it waited, so GTK showed its full window instead of the panel. The tool now keeps answering and checks which window is visible.

**The Windows computer was slower in the evening.** The same program needed 0.70 ms for the second row in the afternoon and 1.85 ms in the evening, and 9 and 18 ms for the Claude Code file. The reason is not known. In phase 6, late in the evening, it was fast again. The results above are from the slow session unless the text says otherwise. Compare two versions only in the same session and in rotating order, as in the next table.

## Compared with 1.0.1

Both versions ran in the same session in rotating order. Medians of four rounds, in milliseconds.

| Operation | Windows, 1.0.1 | Windows, now | Linux, 1.0.1 | Linux, now |
| --- | --- | --- | --- | --- |
| Complete report, 100 rows | 36.6 | 9.52 | 0.255 | 0.194 |
| Complete report, 10,000 rows | 49.9 | 25.0 | 6.18 | 6.15 |
| Search the commands, 50 folders, first time | 26.8 | 28.6 | 0.153 | 0.178 |
| Search the commands, 50 folders, again | 26.8 | 1.94 | 0.153 | 0.023 |
| Check sources that did not change | reads everything | 4.56 | reads everything | 0.037 |
| Claude Code, 1,000 models | 16.1 | 3.26 | 3.95 | 0.879 |
| Codex, 100,000 rows | 55.9 | 51.1 | 16.9 | 15.9 |

The first search is not faster. It now also remembers each folder, which costs about 7% on Windows and 16% on Linux. The search after it repays this. The report with 10,000 rows was measured with 14 rounds on Linux, because four rounds showed a difference that was only noise.

## Compiler options

Medians in milliseconds, size of the app in bytes. The complete report and the unchanged check were the same for all options.

| g++ 14, Linux | Claude Code, 7,000 models | Codex, 100,000 rows | GTK app |
| --- | --- | --- | --- |
| `-O3` | 4.57 | 11.9 | 381,744 |
| `-O2` | 6.06 | 12.5 | 321,984 |
| `-Os` | 8.72 | 12.9 | 214,128 |
| `-O2`, link-time optimization | 5.84 | 12.0 | 234,960 |
| `-O3`, link-time optimization (chosen) | 5.81 | 12.0 | 236,720 |
| Profile-guided | 3.86 | 11.8 | 321,160 |

| MSVC, Windows | Claude Code, 7,000 models | Codex, 100,000 rows | Common-controls app |
| --- | --- | --- | --- |
| `/O2` | 14.0 | 53.5 | 1,401,344 |
| `/O2`, link-time optimization (chosen) | 17.8 | 54.0 | 1,327,104 |
| `/O1` | 15.9 | 55.7 | 1,345,536 |
| `/O1`, link-time optimization | 20.5 | 55.1 | 1,303,040 |

- **Link-time optimization is on in release builds.** It makes the GTK app 38% and the Windows app 5% smaller. The largest accepted Claude Code file takes about 27% longer, which is 1 ms on Linux and 4 ms on Windows. Nobody can notice that, and all other reads take the same time.
- **`/O1` is not used.** It saves 24 kB and makes parsing slower.
- **Profile-guided optimization is not used.** It helps only the largest Claude Code file. It would need stored profiles and a second build for each platform.
- Apple Clang is unchanged, because its result cannot be measured here.
