# <img src="docs/images/agent-usage-monitor.png" width="32" height="32" alt=""> Agent Usage Monitor

See which AI agents are running and check their cumulative usage from your system tray or menu bar. This C++23 desktop app finds running agents and reads local counters for Codex, Claude Code and OpenCode. It keeps token categories separate and marks missing measurements as unavailable.

[Run the app](#run-the-app) · [Screenshots](#screenshots) · [Running agents](#running-agents) · [Data sources](#what-the-numbers-mean) · [Build from source](#build-and-run) · [Changes](CHANGELOG.md) · [Security](SECURITY.md)

## Run the app

1. Download the archive for your OS and CPU and its matching `.sha256` file from the [latest release](https://github.com/stescobedo92/AgentUsageMonitor/releases/latest). You can also [build from source](#build-and-run).
2. Compare the archive's SHA-256 with the checksum. Extract the **entire archive** and open the folder named `AgentUsageMonitor-<version>-<platform>`.
3. Launch the app from that folder.

| System | Archive suffix | Launch |
| --- | --- | --- |
| Windows x64 | `windows-x64.zip` | Double-click `AgentUsageMonitor.exe` or run `.\AgentUsageMonitor.exe` in PowerShell. |
| Linux x64 | `linux-x64.tar.gz` | Run `./AgentUsageMonitor` in a graphical session with GTK 4.6 or newer. |
| macOS Apple silicon | `macos-arm64.zip` | Double-click `AgentUsageMonitor.app` or run `open ./AgentUsageMonitor.app`. |
| macOS Intel | `macos-x64.zip` | Double-click `AgentUsageMonitor.app` or run `open ./AgentUsageMonitor.app`. |

On Windows, keep `Microsoft.WindowsAppRuntime.Bootstrap.dll` beside the EXE and launch the EXE directly. A separate symbolic link can prevent the DLL from loading. The [Visual C++ x64 Redistributable](https://learn.microsoft.com/en-us/cpp/windows/latest-supported-vc-redist) is required. Windows App Runtime 2.7.2 or later in the 2.x family (x64) enables WinUI 3. If framework initialization fails, the app uses Windows common controls.

On macOS, Gatekeeper may block the app because it lacks a Developer ID signature and notarization.

**No window at startup?** Look for the bar chart icon in the notification area or menu bar. Select it for the compact view or choose **Open window** from its menu. The app watches the counter files and updates by itself. **Refresh** reads everything again at once. See the [usage guide](docs/USAGE.md) for controls and limitations.

## Screenshots

These are captures of the running application with synthetic counters in isolated profiles. The running agents are copies of a harmless test program, so the app shows its test mode note. Windows shows the [agent icons](docs/ICONS.md) in both views. The Linux session used GTK 4 under Xvfb with a simulated tray host.

| Windows · WinUI 3 | Linux · GTK 4 |
| :---: | :---: |
| [![Windows tray panel with three running agents, one unidentified program and closed usage cards](docs/images/windows-panel.png)](docs/images/windows-panel.png) | [![Linux compact window with running agents and token counts](docs/images/linux-panel.png)](docs/images/linux-panel.png) |

<details>
<summary>Full reports on Windows and Linux</summary>

**Windows**

![WinUI 3 window with running agents and separate counters for Codex and Claude Code](docs/images/windows-window.png)

**Linux**

![GTK 4 window with running agents, grouped metrics, units and source information](docs/images/linux-window.png)

</details>

**macOS** builds and tests run on Apple silicon and Intel in CI. An AppKit desktop screenshot is not yet available.

## Desktop interfaces

- **Windows** uses WinUI 3, C++/WinRT and native XAML controls. Click a header or focus it with Tab and press Space or Enter. Cards start closed, expand independently and preserve their state across refreshes while present. The flyout grows up to 710 device-independent pixels or 85% of the work area, then scrolls. The icon uses `Shell_NotifyIconW`. Right-click for commands.
- **Linux** uses GTK 4 header bars, lists and themed controls. A [StatusNotifierItem](https://specifications.freedesktop.org/status-notifier-item/latest/status-notifier-watcher.html) and DBusMenu provide the icon and actions. A compatible session bus, watcher and host are required. Desktop settings determine theme, placement and whether a click opens the view or a menu. Wayland positioning is compositor-controlled.
- **macOS** uses Objective-C++ and AppKit, with an `NSStatusItem`, transient popover and grouped [NSTableView](https://developer.apple.com/documentation/appkit/nstableview). The compact view favors primary token counts. The full view shows every available category. Use Command+O, Command+R and Command+Q for the window, refresh and quit.

When the tray is unavailable the main window opens with an explanation and closing it exits. Otherwise closing hides the window. Exit or Quit stops the process. No login item or background service is installed. System-provided window controls and dialogs may follow the OS language.

## Running agents

While a window is visible, the app looks for running agents every 2 to 6 seconds. It shows the process identifier, the running time and how sure it is:

| Label | Meaning |
| --- | --- |
| Confirmed | The program runs from a [known install location](docs/analysis/install-locations.md) of the agent. |
| Probable | Your command starts this program, or its folder looks like the agent's package. |
| Not identified | Only the name matches, so it can be any program. It never gets the name or icon of the agent. |

The app reads the name, identifiers and start time of programs, and the path of those with the name of an agent. It never reads command lines, environments, window titles or memory. Gemini CLI and Aider run inside Node.js and Python, so they can be missing or not identified.

## What the numbers mean

The heading counts detected executables and sources with at least one measured value separately. The time is the local scan time. **Data only** means a compatible file exists without a matching executable. **Partial** indicates missing measurements. **Unavailable** includes missing, inaccessible, empty, unsafe or incompatible sources. Missing measurements have no invented unit or numeric placeholder.

| Agent | Local source and precedence | Measurements and limits |
| --- | --- | --- |
| Codex | `state_5.sqlite` in `CODEX_SQLITE_HOME`, then `CODEX_HOME`, then `~/.codex` | Sums stored [thread counters](https://github.com/openai/codex/blob/main/codex-rs/state/migrations/0001_threads.sql) in `threads.tokens_used` once per thread. Includes archived threads. Forks can share history and deleted threads can be absent. Other schema versions are ignored. |
| Claude Code | `stats-cache.json` in `CLAUDE_CONFIG_DIR` or `~/.claude` | Reads the observed `modelUsage` object. Sums input, output, cache read and cache creation tokens, and web search requests separately. Each category requires a counter on every model. Session and message counts are independent root fields. An ISO `lastComputedDate` is the cache date. This internal cache can be stale, absent or change format. |
| OpenCode | `opencode/opencode.db` under `XDG_DATA_HOME` or `~/.local/share` | Uses [session counters](https://github.com/anomalyco/opencode/blob/dev/packages/core/src/session/sql.ts) in `session_v2` when present, otherwise `session`. Reports `tokens_input`, `tokens_output`, `tokens_reasoning`, `tokens_cache_read` and `tokens_cache_write` separately. Never combines both tables. |
| Gemini CLI, GitHub Copilot CLI, Aider | Executable detection only | No supported local counters. The app gives an explanation instead of an estimate. |

Claude Code fields are `inputTokens`, `outputTokens`, `cacheReadInputTokens`, `cacheCreationInputTokens`, `webSearchRequests`, `totalSessions` and `totalMessages`. Explicit unsigned JSON zero is valid. Default SQLite zeros can mean missing instrumentation, so totals without a positive measurement are omitted. A row with all zero or missing counters marks a measured SQLite report partial. Negative, fractional and overflowing counts are rejected. Token categories may overlap. Coverage follows the records retained locally. The app cannot infer cost, billing periods, remaining quota or organization-wide consumption.

### Discovery and privacy

The monitor looks for `codex`, `claude`, `opencode`, `gemini`, `copilot` and `aider` on absolute PATH entries and in `~/.local/bin`, `~/.opencode/bin` and `~/.npm-global/bin`. Unix also checks `/usr/local/bin`, `/usr/bin`, and on macOS `/opt/homebrew/bin`, requiring execute permission. Windows looks for EXE, CMD, BAT and PS1 files and checks the user npm and WinGet link directories. It skips network drives and UNC paths. Home means USERPROFILE on Windows and HOME on Unix. Source overrides must be absolute. An invalid override can make the source unavailable.

Discovery uses file metadata and never executes agent programs. A same-named shim can be a false positive. Shell aliases, GUI-only installations and other profiles may be missed. A background thread watches the folders that directly contain a counter file and reads a source when it changed. It does not watch subfolders. The monitor has no upload, telemetry or account login. It does not query conversations, conversation titles, authentication files or API keys. SQLite can read pages containing adjacent fields. While an agent has its database open, SQLite can manage WAL sidecars. The JSON statistics file is parsed in memory. See [security boundaries](SECURITY.md) before using redirected or shared directories.

## Build and run

Run the following commands from the project root. The last command in each example starts the app. For packaging, see the [release workflow](.github/workflows/release.yml), [publication checks](docs/RELEASES.md#publication-gates) and [source inventory](docs/source-files.txt).

Use CMake 3.24 or newer, Ninja, Git, a C++23 compiler and an existing vcpkg installation. The pinned [manifest](vcpkg.json) resolves SQLite, nlohmann/json and Google Test into the build tree. Dependency downloads may require network access at build time. Use a new build directory when switching toolchains. No system-wide vcpkg integration is required.

### Windows x64

Use an x64 Developer PowerShell with MSVC, Desktop development with C++, a recent Windows SDK including `cppwinrt.exe` and the vcpkg component. The default path matches Visual Studio 18 Community. Set the environment variable for a different installation.

```powershell
$env:VCPKG_ROOT = 'C:/Program Files/Microsoft Visual Studio/18/Community/VC/vcpkg'
cmake --preset x64-release
cmake --build out/build/x64-release --parallel
ctest --test-dir out/build/x64-release --no-tests=error --output-on-failure
.\out\build\x64-release\AgentUsageMonitor\AgentUsageMonitor.exe
```

The unpackaged WinUI build uses [dynamic runtime initialization](https://learn.microsoft.com/en-us/windows/apps/windows-app-sdk/use-windows-app-sdk-run-time). CMake verifies pinned NuGet downloads and generates C++/WinRT projections. WebView2 metadata satisfies a build dependency. The app creates no browser. Keep the bootstrap DLL beside the executable. The Release preset links SQLite statically. WinUI needs Windows App Runtime 2.7.2 or later in the 2.x family (x64). If initialization fails the same executable uses the built-in Win32 interface. To build only common controls, configure with `-DAUM_WINUI=OFF`. That compact window has fixed dimensions and collapsible native list groups. If groups fail, a flat list keeps the measurements visible. The original blank list was fixed by creating groups before assigning rows to them.

### Linux

Use GCC 14 or newer, or Clang 19 or newer with the GCC 14 library. On Ubuntu 24.04 install `g++-14` and set `CXX=g++-14`. GTK 4.6 or newer with development headers, GLib/GIO and pkg-config are system dependencies. The preset uses the native architecture.

```sh
export VCPKG_ROOT=/absolute/path/to/vcpkg
cmake --preset linux-release
cmake --build out/build/linux-release --parallel
ctest --test-dir out/build/linux-release --no-tests=error --output-on-failure
./out/build/linux-release/AgentUsageMonitor/AgentUsageMonitor
```

To use existing system libraries on Linux, leave VCPKG_ROOT and CMAKE_TOOLCHAIN_FILE unset in a fresh build directory. Provide SQLite 3.37 or newer, nlohmann_json and GTest CMake packages, and GTK development files on the normal search paths. Use supported, patched library builds. A nonstandard library prefix may require a process-local library search path.

### macOS

Use a current Xcode or Command Line Tools installation with Apple Clang, Apple SDK headers for macOS 14 or newer, AppKit and Objective-C++ ARC support. Build for the host architecture. The example uses the SDK's default deployment target.

```sh
export VCPKG_ROOT=/absolute/path/to/vcpkg
cmake --preset macos-release
cmake --build out/build/macos-release --parallel
ctest --test-dir out/build/macos-release --no-tests=error --output-on-failure
open out/build/macos-release/AgentUsageMonitor/AgentUsageMonitor.app
```

For a core-only build use `-DAUM_BUILD_GUI=OFF`. Use `-DBUILD_TESTING=OFF` to omit Google Test. For tests with synthetic data, manual desktop checks and CPack output see [Release builds](docs/RELEASES.md).

## Extending the monitor

Register each command and its fixed source in `detection.cpp`. Keep parsers independent of UI types. Use the path checks in `local_file.cpp`, restrict readers to dedicated aggregate fields and return typed `Usage` results. Add labels and singular/plural units in `usage.cpp` and fixtures covering missing, invalid and overlapping data. `report.cpp` creates the shared display model. Each desktop layer handles its own native controls and tray lifecycle.
