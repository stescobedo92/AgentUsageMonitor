# Building and reviewing releases

## GitHub Actions

[Release builds](../.github/workflows/release.yml) builds, tests and packages all four targets. Only a push of an existing stable version tag such as `v1.0.0` can publish a GitHub Release. A push to the main branch alone only produces workflow artifacts.

| Event | Validation | Saved Actions artifacts | GitHub Release |
| --- | --- | --- | --- |
| Pull request targeting `main` or `master` | Yes | No | No |
| Push to `main` or `master` | Yes | Yes | No |
| Manual dispatch, including a selected tag | Yes | Yes | No |
| Push of `vMAJOR.MINOR.PATCH` | Yes | Yes | After all four jobs pass |
| Tag deletion, prerelease suffix, other tag or another branch push | No | No | No |

GitHub must have the workflow on the default branch for manual dispatch. Adjust the branch filter if a different default is chosen. Numeric components cannot have leading zeros except for zero itself. The tag must match the manifest version and all CMake archive names. Update both versions together and describe the changes in the [change log](../CHANGELOG.md). The release links to it.

| Hosted runner | Preset | Archive |
| --- | --- | --- |
| Windows 2025, x64 | `x64-release` | Windows ZIP with SQLite linked into the executable and the Windows App Runtime bootstrap DLL |
| Ubuntu 24.04, x64 | `linux-release` | Linux tar.gz with an executable using system GTK |
| macOS 15, Apple silicon | `macos-release` | ZIP containing an AppKit application bundle |
| macOS 15 Intel | `macos-release` | Separate ZIP containing the x86_64 application bundle |

The Windows preset uses the x64-windows-static-md-release community triplet. A change to its availability or port compatibility can require a new baseline. The matrix runs independently with a 45-minute limit per job. It checks out vcpkg at the pinned manifest baseline and bootstraps it in the runner workspace. The Linux job obtains GTK development files, D-Bus, Xvfb, xauth, xdotool, ImageMagick and Python bindings on the disposable runner. The Windows job uses the Visual Studio developer environment. Hosted runners need network access to restore dependencies.

Each job configures a Release build with tests and the GUI enabled, builds with Ninja and runs CTest with an empty suite treated as an error. Linux also checks ELF search paths, tests the release gates offline and exercises the GTK application with and without a simulated tray host. macOS checks the native architecture with `lipo`. Each job runs the Python archive regression tests, builds a CPack archive with usage instructions and notices, and checks its SHA-256 file and allowed contents.

For eligible runs each successful job uploads only the verified archive and checksum to workflow storage for 14 days, subject to repository policy. Download the artifact matching the platform and commit, then unpack the outer Actions archive. The inner ZIP or tar.gz preserves the application layout and executable bits.

### Publication gates

Build jobs have `contents: read`. Only the tag-only publication job has `contents: write`. This job waits for the complete matrix, serializes publication per tag and downloads the current run's artifacts into separate directories with digest checking. It does not check out source or execute downloaded files. It validates the stable tag, exact filenames and SHA-256 values again, then checks that the [remote tag still resolves to the tested commit](https://docs.github.com/en/rest/commits/commits#get-a-commit). Only the final step receives the GitHub token as a CLI environment variable.

[GitHub CLI](https://cli.github.com/manual/gh_release_create) uses `--verify-tag`. The workflow does not create a tag or overwrite release assets. It attaches four archives and four corresponding `.sha256` files. Names follow `AgentUsageMonitor-<version>-<platform>`, with platforms `windows-x64`, `linux-x64`, `macos-arm64` and `macos-x64`. GitHub may separately provide automatic source downloads. The Actions retention period does not limit published release assets.

Creation, asset upload and publication are separate operations. A failed upload can leave a draft. Inspect that draft and existing release state before retrying. Protect version tags against unauthorized creation, replacement or deletion and review workflow changes before granting release rights. The last tag check cannot prevent a later race. Releases inherit repository visibility. Review author and committer metadata before exposing any history publicly.

See GitHub's [runner list](https://docs.github.com/en/actions/reference/runners/github-hosted-runners), [workflow syntax](https://docs.github.com/en/actions/reference/workflows-and-actions/workflow-syntax) and [artifact action](https://github.com/actions/upload-artifact). Hosted images and system libraries can change. Both macOS runner labels must remain available for publication. Each macOS archive targets one CPU. The matrix does not cover ARM Windows, other Linux distributions or portable installers.

The [v1.0.0 tag run](https://github.com/stescobedo92/AgentUsageMonitor/actions/runs/50903566736) built and published all four archives and their checksums. Always use the checksum of the [published archive](https://github.com/stescobedo92/AgentUsageMonitor/releases/tag/v1.0.0) for distribution. A separate branch build of the same commit can produce different bytes.

## Run the checks locally

Build with the [platform instructions](../README.md#build-and-run). Python 3.9 or newer is required only for these extra scripts. This example uses Windows PowerShell and an interactive Windows desktop with WinUI 3 available.

```powershell
$exe = './out/build/x64-release/AgentUsageMonitor/AgentUsageMonitor.exe'
$agents = './out/build/x64-release/tests/waiting_program.exe'
powershell.exe -NoProfile -Sta -File tests/windows_desktop.ps1 -Executable $exe -Agents $agents
powershell.exe -NoProfile -Sta -File tests/windows_desktop.ps1 -Executable $exe -Keyboard
python -m unittest discover -s tests -p '*_test.py' -v
cpack --config out/build/x64-release/CPackConfig.cmake -C Release
python tools/verify_package.py out/build/x64-release/packages windows-x64
```

The first desktop test drives UI Automation patterns. It starts copies of `waiting_program` that have the names of agents and only wait. The second uses actual Tab, Space and Enter events. It verifies process ownership and panel visibility before sending each key. Leave the desktop idle during this optional check. Exit code 2 with a foreground-permission message means the keyboard run was skipped before input. Retry in an active desktop session. Treat any other nonzero result as a failure. The test uses a temporary profile and simulates the notification callback. It never intentionally clicks the user's taskbar. The hosted Windows job does not rely on desktop focus or the WinUI runtime.

On Linux, use a Python interpreter with dbus and GI bindings in an isolated X11 session. This example assumes the vcpkg build. Add `--system-libraries` to the verifier for a local build using distribution packages.

```sh
dbus-run-session -- xvfb-run -a /usr/bin/python3 tests/linux_desktop.py ./out/build/linux-release/AgentUsageMonitor/AgentUsageMonitor ./out/build/linux-release/tests/waiting_program
python3 -m unittest discover -s tests -p '*_test.py' -v
cpack --config out/build/linux-release/CPackConfig.cmake -C Release
python3 tools/verify_package.py out/build/linux-release/packages linux-x64
```

On an Apple silicon Mac, run the following after building and testing. Use `macos-x64` on an Intel Mac.

```sh
python3 -m unittest discover -s tests -p '*_test.py' -v
cpack --config out/build/macos-release/CPackConfig.cmake -C Release
python3 tools/verify_package.py out/build/macos-release/packages macos-arm64
```

Use a clean, private build tree. The verifier expects one archive and one checksum plus the CPack working directory. Check the checksum against a trusted source before extraction. Local builds using system libraries may need different notices before redistribution. Sign and test distribution builds intentionally. App signing and macOS notarization are outside this workflow.

### Test the workflow without GitHub

Run `python3 tests/release_workflow.py -v` on Linux with Bash, PyYAML and the standard checksum utilities. Three tests exercise the macOS shell step with a substitute for `lipo`. They check the argument order for both CPUs, failure propagation and rejection of unknown platforms. The executable must come before `-verify_arch` because every following argument names an architecture.

Six tests run the two publication shell blocks against temporary fixtures. A local function substitutes for GitHub CLI. Its isolated PATH excludes the real CLI, and no GitHub token is passed. Cases cover the exact eight assets, missing architecture, checksum mismatch, invalid tag, mismatched package version and a moved tag. These tests cannot validate remote authorization, runner availability, Apple SDK compilation or release visibility.

## Source inventory

[The inventory](source-files.txt) lists the project files. The only binary entries are the README icon and the reviewed pictures in `docs/images/` and `docs/screenshots/`. The icon comes from `aum::iconPixels`. Both Windows and Linux captures use isolated profiles with synthetic counters. Keep raw captures and mockups in `out/previews/`. Use English for project text and commit messages.

Run these checks from the project root.

```sh
python3 tools/review_sources.py
python3 tools/review_sources.py --hashes
actionlint .github/workflows/release.yml
```

Use `python` on Windows. The source review compares the inventory to files outside designated local directories. It rejects links, unexpected file types, modified images and common secret patterns in UTF-8 text. Inspect the pixels and metadata of any new capture before updating the SHA-256 values in `docs/reviewed-images.txt`. Save local checksums under `out/`.

Exclude IDE state, builds, scratch scripts, test logs, generated projections, dependency trees, archives, user CMake presets, local agent directories, credentials, transcripts, cache JSON and SQLite databases including their sidecars. [Ignore rules](../.gitignore) are a second precaution. Keep credentials and real samples outside the project even when ignored. Use an explicit file list for a future upload and inspect staged changes. The inventory checker is a local aid with limited pattern coverage. It cannot establish that a file contains no confidential information.
