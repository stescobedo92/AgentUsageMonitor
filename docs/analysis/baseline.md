# Baseline of 1.0.1

Measured on 2026-12-26 at commit `6fb020c`, before any product change. Later phases compare against this page.

**Computer.** 12th-generation Intel desktop processor with 24 threads, Windows 11 build 26300, MSVC 19.52, Windows App Runtime 2.7.2. Linux runs in an Ubuntu 24.04 container on the same computer with g++ 13.3, GTK 4.14.5 and SQLite 3.45.1. Compare Linux only with Linux.

## Tests and checks

| Check | Windows | Linux |
| --- | --- | --- |
| Release build | 0 warnings with `/W4` | 0 warnings with `-Wall -Wextra -Wpedantic` |
| Google Test, WinUI or GTK build | 31 of 31 | 29 of 29 |
| Google Test, common-controls build | 31 of 31 | - |
| Desktop test | `windows_desktop.ps1` passed | `linux_desktop.py` passed |
| Package verifier | ZIP passed, 6 files | tar.gz passed, 2 files with system libraries |
| Python tests | 10 of 10 | Release gates: 9 of 9 |
| `-Werror` with g++ 14 and clang 18 | - | 29 of 29 each |
| Address and undefined behavior sanitizers with leak check | Not run | 29 of 29, no report |
| Thread sanitizer | - | 29 of 29, no report |
| cppcheck 2.13, exhaustive | Windows files not checked | 6 style notes, no error or warning |
| clang-tidy 18 | Windows files not checked | 118 findings |

Most clang-tidy findings are style rules: 42 magic numbers and 29 C variadic calls. Two report widening after a multiplication and one a switch without a default. Phase 4 reviews all of them.

Not run:

- `windows_desktop.ps1 -Keyboard` sends real keystrokes to the active desktop and needs an unattended computer.
- macOS was not tested locally. The [CI run of this commit](https://github.com/stescobedo92/AgentUsageMonitor/actions/runs/50909212630) built, tested and packaged it.

## Application

`tools/measure_app.py` starts the app 15 times with invented data, then watches one instance at rest.

| Metric | WinUI | Common controls | GTK |
| --- | --- | --- | --- |
| Executable | 1,475,072 bytes | 1,362,432 bytes | 295,160 bytes |
| Startup, median | 119.4 ms | 20.3 ms | 54.8 ms |
| Startup, first run | 178.9 ms | 52.1 ms | 57.2 ms |
| CPU at rest | 0.17 million cycles in 30 s | 0 in 25 s | 0 wakeups in 25 s |
| Private memory | 76.1 MiB | 2.2 MiB | 59.2 MiB |
| Resident memory | 129.4 MiB | 15.2 MiB | 106.9 MiB |

The WinUI package also contains a 394,080-byte bootstrap library. Startup ends when the windows exist or the tray icon is registered. A cold file cache was not measured because it needs a restart or administrator rights.

The wakeups count only the main thread. The script now counts all threads.

The app is idle because it does nothing between manual refreshes. It cannot notice a change by itself.

## Reading latency

`benchmarks/usage_benchmark.cpp`, median of three repetitions. The complete report also searches 40 directories for each command.

| Benchmark | Windows | Linux |
| --- | --- | --- |
| Complete report, 100 rows per database | 40.9 ms | 0.257 ms |
| Complete report, 10,000 rows | 49.9 ms | 4.55 ms |
| Complete report, 100,000 rows | 161 ms | 38.5 ms |
| Codex, 1,000 threads | 1.56 ms | 0.174 ms |
| Codex, 100,000 threads | 25.3 ms | 12.3 ms |
| Codex, 1,000,000 threads | 549 ms | 120 ms |
| OpenCode, 100,000 sessions | 82.0 ms | 24.1 ms |
| Claude Code, 4 models | 0.996 ms | 0.012 ms |
| Claude Code, 1,000 models | 16.2 ms | 3.71 ms |
| Claude Code, 7,000 models | 509 ms | 132 ms |
| Detection, 10 directories | 5.08 ms | 0.030 ms |
| Detection, 50 directories | 27.7 ms | 0.147 ms |
| Detection, 200 directories | 108 ms | 0.615 ms |

The interface checks for a finished report every 60 ms, which adds up to 60 ms to each refresh.

## Complexity of the hot paths

| Path | Today | Observation |
| --- | --- | --- |
| Refresh | Everything, every time | No change detection. An unchanged source is read and parsed again. |
| Codex and OpenCode totals | O(rows) | One pass in one read transaction. The 3-second limit bounds it. |
| Claude Code cache | O(models²) | Seven times more models take 31 times longer on Windows and 36 times on Linux. |
| Agent detection | O(agents × suffixes × directories) | About 0.5 ms per PATH directory on Windows. With 40 directories this is about half of a normal refresh there. |
| Interface update | O(rows) | Rebuilds every row. |

The quadratic case comes from the callback form of `nlohmann::json::parse`. After each nested object it searches all earlier siblings for a discarded value (`json_sax.hpp`, `end_object`). The size limits cap it at about half a second, on a worker thread. Phase 4 replaced it with a streaming reader.

## Security of the binaries

- Windows: high-entropy ASLR, DEP, Control Flow Guard and a load flag limited to the application folder and System32.
- Linux: PIE, full RELRO, stack protector, no executable stack and no library search path.
- No executable imports a function that starts a process or opens a network connection. Checked in the import tables of all three.

## Pictures

| State | Pictures |
| --- | --- |
| Tray icon | ![Blue rounded square with three white bars](../screenshots/baseline/tray-icon.png) |
| Report window | [WinUI](../screenshots/baseline/winui-full-window.png), [common controls](../screenshots/baseline/classic-full-window.png), [GTK](../screenshots/baseline/gtk-full-window.png) |
| Compact panel | [WinUI collapsed](../screenshots/baseline/winui-full-panel-collapsed.png), [first cards expanded](../screenshots/baseline/winui-full-panel-expanded.png), [last cards expanded](../screenshots/baseline/winui-full-panel-expanded-end.png), [GTK](../screenshots/baseline/gtk-full-panel.png) |
| Partial data and data without a command | [WinUI](../screenshots/baseline/winui-partial-window.png), [common controls](../screenshots/baseline/classic-partial-window.png), [GTK](../screenshots/baseline/gtk-partial-window.png) |
| Unavailable | [WinUI](../screenshots/baseline/winui-unavailable-window.png), [common controls](../screenshots/baseline/classic-unavailable-window.png), [GTK](../screenshots/baseline/gtk-unavailable-window.png) |
| No agents | [WinUI](../screenshots/baseline/winui-empty-window.png) |

The tray icon picture contains the pixels that the Linux build sends to the desktop. Windows uses the same array. It is not captured from the Windows notification area because that would show the owner's other icons.

![WinUI report window of 1.0.1 with invented totals for Codex, Claude Code and OpenCode](../screenshots/baseline/winui-full-window.png)

## Reproduce

```sh
cmake --preset linux-release -DAUM_BUILD_BENCHMARKS=ON
cmake --build out/build/linux-release
out/build/linux-release/benchmarks/usage_benchmark --benchmark_repetitions=3
dbus-run-session -- xvfb-run -a python3 tools/measure_app.py <executable>
```

On Windows use the `x64-release` preset and `python tools/measure_app.py <executable>`. Add `--titles "Agent Usage Monitor"` for the common-controls build. The script needs Python 3.10.
