# Evidence

Every picture shows a running build with invented counters. A feature without a complete row is not finished.

| Feature | Pictures | Automated tests | Platforms captured |
| --- | --- | --- | --- |
| Interface of 1.0.1, before the redesign: report window | [WinUI](screenshots/baseline/winui-full-window.png), [common controls](screenshots/baseline/classic-full-window.png), [GTK](screenshots/baseline/gtk-full-window.png) | `tests/windows_desktop.ps1`, `tests/linux_desktop.py` | Windows, Linux |
| Interface of 1.0.1: compact panel | [WinUI collapsed](screenshots/baseline/winui-full-panel-collapsed.png), [WinUI expanded](screenshots/baseline/winui-full-panel-expanded.png), [WinUI last cards](screenshots/baseline/winui-full-panel-expanded-end.png), [GTK](screenshots/baseline/gtk-full-panel.png) | Same as above | Windows, Linux |
| Interface of 1.0.1: unavailable sources | [WinUI](screenshots/baseline/winui-unavailable-window.png), [common controls](screenshots/baseline/classic-unavailable-window.png), [GTK](screenshots/baseline/gtk-unavailable-window.png) | `tests/usage_test.cpp`, `tests/sqlite_test.cpp` | Windows, Linux |
| Interface of 1.0.1: partial totals and data without a command | [WinUI](screenshots/baseline/winui-partial-window.png), [common controls](screenshots/baseline/classic-partial-window.png), [GTK](screenshots/baseline/gtk-partial-window.png) | `tests/usage_test.cpp`, `tests/detection_test.cpp` | Windows, Linux |
| Interface of 1.0.1: tray icon | [Icon pixels](screenshots/baseline/tray-icon.png) | `tests/linux_desktop.py` | Linux. See [baseline](analysis/baseline.md#pictures) for Windows. |
| Interface of 1.0.1: no agents found | [WinUI](screenshots/baseline/winui-empty-window.png) | `tests/detection_test.cpp` | Windows |
| Error states: damaged, missing and unsupported sources give a plain reason and no number | [WinUI window](screenshots/error-states/winui-unavailable-window.png), [WinUI panel](screenshots/error-states/winui-unavailable-panel.png), [common controls](screenshots/error-states/classic-unavailable-window.png), [GTK](screenshots/error-states/gtk-unavailable-window.png) | `tests/fault_test.cpp`, `tests/platform_test.cpp`, `tests/usage_test.cpp`, `tests/sqlite_test.cpp` | Windows, Linux |

## macOS status

macOS pictures are pending because no Mac is available locally. The [CI run of v1.0.1](https://github.com/stescobedo92/AgentUsageMonitor/actions/runs/50909212630) built, unit tested and packaged the AppKit version on Apple silicon and Intel runners. That run does not open the window, so it proves nothing about its appearance.

## Capture steps

Run a build from a folder with normal integrity. Each script creates a temporary profile with `tools/synthetic_profile.py` and deletes it afterwards.

```powershell
powershell.exe -NoProfile -Sta -File tools/capture_windows.ps1 -Executable <exe> -Output out/previews -Scenario full -Prefix winui-full-
powershell.exe -NoProfile -Sta -File tools/capture_windows.ps1 -Executable <exe> -Output out/previews -Scenario full -Interface classic -Prefix classic-full-
```

```sh
dbus-run-session -- xvfb-run -a -s "-screen 0 1280x1000x24" \
  /usr/bin/python3 tools/capture_linux.py <executable> out/previews --scenario full --prefix gtk-full-
```

Inspect the pixels and metadata of a new picture, copy it to `docs/screenshots/<feature>/` and add its SHA-256 to `docs/reviewed-images.txt` and its path to `docs/source-files.txt`.
