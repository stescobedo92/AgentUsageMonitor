# Security and robustness review

Reviewed on 2026-12-21. This is a scoped local review of the desktop application, parsers, build inputs, workflow and archive checks. A passing test or a clean scan only describes the cases and versions examined.

## Trust boundaries

Run as the ordinary user who owns the profile. The desktop, user environment, build workspace, toolchain and OS libraries must be trusted. Treat agent files as untrusted input. The app reads named local aggregate sources and does not execute agents, invoke a shell, request credentials, fetch account information or send usage to an external service. Build tools download dependencies separately.

The app may expose counters to people who can see the screen and to accessibility clients in the same desktop session. D-Bus publishes icon, title and menu commands. A local session-bus peer can request supported actions, including showing or closing the window. A tray host is not a security boundary. Keep real profiles outside build, test and source directories.

## Findings and changes

| Area | Finding | Change and evidence |
| --- | --- | --- |
| Local files | Name checks left a gap before opening the JSON file. Parent redirects and database sidecars were insufficiently checked. | Reject relative paths, embedded NULs, redirected directories, non-regular sources and multiple links. Windows also rejects alternate streams, UNC paths and mapped drives. Check JSON size, type and link count on the opened handle. Use no-follow and nonblocking reads on Unix. Cover links, a FIFO and sidecars in detection and database tests. |
| JSON | A small file can contain many nested structures or dense arrays. | Cap input at 4 MiB, depth at 32 and parser events at 100,000. Reject duplicate keys, trailing NULs, invalid types, negative and overflowing counts. Parser diagnostics stay out of the UI. Regression tests exercise malformed and dense fixtures. |
| SQLite | Separate schema checks and reads could observe different snapshots. Database objects could shadow metadata queries. | Use a single read transaction and direct metadata PRAGMAs. Require stored columns in ordinary tables. Disable views, triggers and trusted schema, restrict reads with an authorizer and disallow virtual tables in prepared queries. Bound record size, SQL, column count, expression depth and VM operations. Test lookalike metadata, generated fields, views, WAL visibility, busy databases and missing measurements. |
| Desktop and process | Short activation changes could hide the panel during keyboard navigation. Unbounded menu batches could cause repeated actions or large replies. | Recheck foreground ownership after activation settles. Limit menu groups to 64 entries before dispatch and coalesce overlapping tray-host probes. Tests cover independent expansion, refresh, missing data, oversized requests and tray loss at startup. |
| Windows dependencies | A cache marker could outlive the files it represented. SDK 1.8 reached its published servicing date. The default loader search was wider than needed. | Recheck archive hashes and refresh selected inputs on every configure. Use Windows App SDK 2.7.2 with a matching minimum runtime or newer 2.x. Restrict static imports to the app directory and System32 and set default process DLL directories. Enable Control Flow Guard. See [Microsoft servicing dates](https://learn.microsoft.com/en-us/windows/apps/windows-app-sdk/release-channels) and [loader guidance](https://learn.microsoft.com/en-us/windows/win32/dlls/dynamic-link-library-security). |
| Windows package metadata | Binary inspection found absolute developer paths in C++/WinRT source locations and the SQLite DLL debug record. | Disable WinRT source location strings and use the static SQLite library with the dynamic MSVC runtime in the Release preset. Check archive contents for common private markers and profile paths in ASCII and UTF-16. |
| Linux loader | A build using a custom prefix embedded a temporary library search path with a trailing empty element. The packaged executable already removed it. | Disable build RPATH and leave install RPATH empty. Check both binaries with readelf. Enable stack protection, RELRO, immediate binding and a non-executable stack. |
| Workflow and archives | An archive could be expanded before size checks. Broad output patterns could collect extra files. | Bound compressed and expanded input, count and member types. Reject stray files, links, unsafe permissions and unexpected paths. Check exact runtime contents, Unix execute bits and SHA-256. CI selects the two verified filenames and skips artifact storage for pull requests. Eight Python regressions exercise the verifier. |

## Dependencies checked

- Windows used the pinned vcpkg baseline in [vcpkg.json](vcpkg.json), SQLite 3.55.0, nlohmann/json 3.12.0 and test-only Google Test 1.18.0. The local Ubuntu 26.04.1 WSL build used distribution libraries instead, with SQLite 3.46.1-9ubuntu0.5, nlohmann/json 3.11.3, Google Test 1.17.0 and GTK 4.22.4. See [SQLite defensive guidance](https://www.sqlite.org/security.html), the [SQLite vulnerability list](https://www.sqlite.org/cves.html) and [Ubuntu USN-9259-1](https://ubuntu.com/security/notices/USN-9259-1). Distribution fixes can be backported.
- Checked the four [WinUI build inputs](AgentUsageMonitor/ui/windows/winui.cmake) against the NuGet catalog SHA-512 values. CMake pins SHA-256 hashes and uses TLS verification. Foundation provides the bootstrap DLL. WebView2 1.0.3719.77 supplies metadata only. The runtime is provided by Windows, with a common-controls fallback when bootstrap initialization fails.
- Compared direct package IDs against the [NuGet vulnerability feed](https://learn.microsoft.com/en-us/nuget/api/vulnerability-info) and consulted published advisory pages for [Windows App SDK](https://github.com/microsoft/WindowsAppSDK/security/advisories), [nlohmann/json](https://github.com/nlohmann/json/security/advisories) and [Google Test](https://github.com/google/googletest/security/advisories). These checks did not identify a direct matching advisory requiring another change. They do not cover all transitive, runtime, system or future vulnerabilities.
- All three GitHub actions are pinned to full commit IDs. Checkout does not persist credentials. Builds have read-only contents access. Only publication on a version tag grants contents write access. The publication job consumes four verified archive pairs without checking out or running the tagged source. It uses the automatic GitHub token. Protect tags and review code before authorizing a release. See [GitHub secure use](https://docs.github.com/en/actions/reference/security/secure-use). Review changes to workflow scripts and dependency pins before running them on trusted infrastructure.

## Local verification

| Check | Result |
| --- | --- |
| Windows x64 MSVC Release with WinUI | 31 of 31 Google Tests passed, including native list grouping, actual row text and compact state |
| Windows x64 Release built with WinUI disabled | 31 of 31 Google Tests passed in a separate build |
| Ubuntu x64 under WSL, GCC Release | 29 of 29 Google Tests passed |
| Linux core, AddressSanitizer and UndefinedBehaviorSanitizer | 29 of 29 passed with leak detection enabled. GUI libraries were outside this sanitizer run. |
| Linux packaged app on Xvfb | Fallback without a watcher, simulated registration, menu bounds, compact view, full window and exit passed. The virtual display reported DRI3 warnings with software rendering. |
| Python verifier | 8 of 8 passed on both Windows and Linux. Windows ZIP and Linux tar.gz were checked and extracted locally. |
| Offline release workflow | 9 of 9 passed on Linux. Three checks cover the macOS architecture command and six cover publication using synthetic archives and a substitute CLI. |
| Static checks | Cppcheck 2.14.0 exhaustive warning, performance and portability checks for Windows and Linux C++ sources. No diagnostics in the final run. actionlint 1.7.12 accepted the workflow. |

The Windows UI Automation check uses generated counters. It tests hidden startup, a simulated tray notification, accessible headers, resizing, independent expansion, refresh, reopening and exit. Keyboard testing is separate. Some attempts stopped before input with **No foreground permission to test keys**. Such attempts are excluded from successful results. The script returns 2 for this condition. The independent keyboard rerun passed with Tab, Space and Enter, including resizing and state retention after refresh. See [reproduction commands](docs/RELEASES.md).

## Hosted verification

The [v1.0.0 workflow](https://github.com/stescobedo92/AgentUsageMonitor/actions/runs/50903566736) passed on Windows x64 (31 Google Tests), Linux x64 and both macOS CPUs (29 each). All four jobs passed eight archive tests. The tag job published the four packages with checksums. The macOS jobs checked the binaries with `lipo` and did not exercise the AppKit interface.

## Residual risks and limits

- A writable or changing profile is not a sandbox. An attacker controlling the user's directories can replace parent components or SQLite sidecars between checks. Mounts, synchronization agents and redirected storage may perform I/O outside the local disk. Some legitimate redirected profiles are rejected. Use private, local directories.
- SQLite opens the main database read-only. SQLite may manage [WAL shared-memory files](https://www.sqlite.org/wal.html), and physical pages can contain unrelated fields. Queries never select message bodies or credentials. The statistics JSON is parsed in memory, including unknown fields. The app cannot prove a correctly named file is genuine or that reported counters are accurate.
- The 150 ms SQLite busy timeout and three-second progress callback limit typical contention and VM work. They cannot interrupt a stalled filesystem call. Closing the app stops a query early, but waits for a stalled filesystem call. Resource caps can exclude unusually large but valid data.
- The local user can replace binaries or trusted build inputs. Checksums detect accidental changes only when compared with a trusted reference. The archive verifier is intended for local build outputs and cannot authenticate arbitrary downloads. Review package provenance, redistribution terms and signing before public distribution.
- Developer ID signing, notarization, interactive macOS testing, physical Linux desktop tray testing, Wayland testing, screen-reader certification and exhaustive fuzzing remain outside this review. Recheck support status and advisories before each release. Report problems privately to the maintainer with minimal synthetic steps. Do not attach profile files, conversation logs, credentials or real usage screenshots.
