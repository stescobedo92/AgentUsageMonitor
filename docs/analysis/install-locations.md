# Install locations of the agents

`process/locations.cpp` compares the path of a running program with these folders. State of 2026-12-26. Nothing was installed or run to collect them.

**C** is confirmed in documentation, source or package contents of the vendor. **U** was reported by a user in the vendor's tracker. **I** is inferred from a convention of the package manager. A missing entry can only lower the level that the app shows. A program becomes a confirmed agent only inside one of these folders.

`WG` is `%LOCALAPPDATA%\Microsoft\WinGet\Packages\<id>_*`.

| Agent | Installed by | Program | |
| --- | --- | --- | --- |
| Claude Code | Script, Linux and macOS | `~/.local/share/claude/versions/<version>`, a file named after the version | [C](https://code.claude.com/docs/en/setup.md) |
| | Script, Windows | `%USERPROFILE%\.local\bin\claude.exe`. An update renames the old file to `claude.exe.old.<number>`. | [C](https://code.claude.com/docs/en/troubleshoot-install.md) |
| | npm | `@anthropic-ai/claude-code/bin/claude.exe` on every system | [C](https://registry.npmjs.org/@anthropic-ai/claude-code/latest) |
| | WinGet, Homebrew | `WG`, `Caskroom/claude-code*` | U, I |
| | Linux packages | `/usr/bin/claude` | C |
| | Claude desktop app | A private copy in `Claude/claude-code` of the user's application data | [U](https://github.com/anthropics/claude-code/issues/114852) |
| | Visual Studio Code, Cursor, Windsurf | `~/.vscode*/extensions/anthropic.claude-code-*/resources/native-binary`, also `.cursor*` and `.windsurf*` | C for the extension, I for the last two folders |
| Codex | Script | `~/.codex/packages/standalone/releases/<version>/bin/codex`, or below `CODEX_HOME` | [C](https://chatgpt.com/codex/install.sh) |
| | npm | `@openai/codex-<system>/vendor/<target>/bin/codex` | [C](https://registry.npmjs.org/@openai/codex/latest) |
| | WinGet | `WG\codex-x86_64-pc-windows-msvc.exe`, with the name of the download | [C](https://github.com/microsoft/winget-pkgs/tree/master/manifests/o/OpenAI/Codex) |
| | ChatGPT app | `resources\codex.exe` of the app, `%LOCALAPPDATA%\OpenAI\Codex\bin`, `/usr/lib/chatgpt/resources` | C, [U](https://github.com/openai/codex/issues/67410) |
| | Visual Studio Code, Cursor, Windsurf | `~/.vscode*/extensions/openai.chatgpt-*/bin`, also `.cursor*` and `.windsurf*` | C for the extension, I for the last two folders |
| OpenCode | Script | `~/.opencode/bin/opencode` | [C](https://opencode.ai/v2/install) |
| | npm | `@opencode/cli/bin/opencode.exe`, `opencode-ai/bin/opencode.exe` | [C](https://registry.npmjs.org/@opencode/cli/latest) |
| | WinGet, Homebrew, Scoop | `WG`, `Cellar/opencode*`, `~\scoop\apps\opencode` | I |
| GitHub Copilot CLI | Script | `~/.local/bin/copilot`, `/usr/local/bin/copilot` | [C](https://gh.io/copilot-install) |
| | WinGet | `%LOCALAPPDATA%\GitHubCopilotCLI\copilot.exe`, `WG` | [C](https://github.com/microsoft/winget-pkgs/tree/master/manifests/g/GitHub/Copilot), U |
| | npm | `@github/copilot-<system>/copilot` | [C](https://registry.npmjs.org/@github/copilot/latest) |
| Aider | Script, Windows | The launcher `%USERPROFILE%\.local\bin\aider.exe`, which waits for Python | [C](https://github.com/astral-sh/uv/blob/main/docs/reference/storage.md) |

An npm package is confirmed only when its `node_modules` belongs to a folder with the user's commands. In any other folder it is probable.

## Names that need care

- **Linux.** GitHub Copilot CLI contains Node, which renames the process to `MainThread` or `node-MainThread` ([U](https://github.com/github/copilot-cli/issues/3962)). The app looks at the location of programs with these two names.
- **Linux and macOS.** Claude Code can appear under its version number ([U](https://github.com/anthropics/claude-code/issues/12433) for macOS, I for Linux). The app looks at the location of programs whose name has only digits and dots.
- **Gemini CLI** and, outside Windows, **Aider** are scripts. The running program is Node or Python. A process with the name `aider` is shown as not identified, because any script can have this name. Gemini CLI usually has the name of Node and is missing. More would need the command line.
- **Codex** on Linux hides the path of some helper programs, such as its sandbox, with `PR_SET_DUMPABLE`. The published source does not do that in the `codex` command. A program that does it is not identified.

## Programs that are not the agent

These have the file name of an agent and are left out: the Claude desktop app, the window of the ChatGPT app (`Codex.exe`), the OpenCode desktop app on macOS and the `copilot` launcher inside Visual Studio Code. The desktop app of OpenCode on Linux is `/usr/bin/opencode`, like the command, so it can appear as probable.
