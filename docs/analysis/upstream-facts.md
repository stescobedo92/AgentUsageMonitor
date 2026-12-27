# Upstream facts

Checked on 2026-12-26. **Verified** means the statement was read in the linked official page or source file. **Reported** means it comes from an issue, search summary or third party. **Unverified** items must not be relied on in code.

## Source repositories

| Repository | Commit reviewed | License |
| --- | --- | --- |
| [AgentUsageMonitor](https://github.com/stescobedo92/AgentUsageMonitor) | `6fb020c`, tag `v1.0.1`, equal to the remote `main` | No license file in the repository |
| [Toasty fork](https://github.com/stescobedo92/toasty) | `c1aadcc`, version 0.8.1 | MIT, copyright 2026 Scott Hanselman |
| [Codex](https://github.com/openai/codex) (reference only) | `2c3aa99b28a4` | Not copied |

No Toasty code or artwork is copied. Its ideas are reimplemented. Copying anything later requires adding its MIT notice.

## Can a finished task be measured?

The redesign wants a token delta for each finished task. This depends on each agent's local counter.

| Agent | Local counter | When it changes | Consequence |
| --- | --- | --- | --- |
| Codex | `threads.tokens_used` in `state_5.sqlite` | **Verified** in [`extract.rs`](https://github.com/openai/codex/blob/main/codex-rs/state/src/extract.rs): each `TokenCount` event stores the cumulative total of that thread. | A delta of the total is measurable. There is no input/output split. Write timing relative to the hook is not documented, so wait a bounded time for the change. |
| Claude Code | `modelUsage` in `stats-cache.json` | **Reported**: a cache that advances by day and has [stalled for weeks](https://claudeissues.com/issue/46139-stats-cache-not-updating-since-march-2-2026-283-sessions-not-tracked). `lastComputedDate` marks its position. | A per-task delta is normally **Unavailable**. Never show the unchanged cache as zero usage. |
| OpenCode | `session_v2` or `session` in `opencode.db` | **Unverified** timing | Measurable when the stored counters change. |
| Gemini CLI, Copilot CLI, Aider | None supported | - | Always Unavailable. Duration and events only. |

Alternatives considered for Claude Code:

- **Transcripts** contain per-message usage. Reading them breaks the rule that the app never reads conversations. Rejected.
- **Hook input** has a `context_window` object. The [hooks reference](https://code.claude.com/docs/en/hooks) documents only `context_window_size`, the capacity of the model. It is not usage.
- **Status line input** describes the tokens [currently in the context](https://code.claude.com/docs/en/statusline), not a session total.
- **OpenTelemetry** defines `claude_code.token.usage` and a Prometheus exporter on the loopback interface ([monitoring](https://code.claude.com/docs/en/monitoring-usage), read as a summary). It would give real per-type counters without reading conversations, but changes the user's agent environment and needs a local HTTP client. Left as an owner decision.

## Hook interfaces

| Agent | User-level file | Launch | Events used | Timeout |
| --- | --- | --- | --- | --- |
| [Claude Code](https://code.claude.com/docs/en/hooks) | `settings.json` in `CLAUDE_CONFIG_DIR` or `~/.claude` | **Verified**: `args` present means the program is started directly with no shell | `SessionStart`, `Stop`, `StopFailure`, `PermissionRequest`, `PostToolUseFailure`, `Notification`, `SessionEnd` | Seconds, default 600. `SessionEnd` hooks share 1.5 seconds. |
| [Codex](https://learn.chatgpt.com/docs/hooks) | `hooks.json` in `CODEX_HOME` or `~/.codex` | **Verified** in [`command_runner.rs`](https://github.com/openai/codex/blob/main/codex-rs/hooks/src/engine/command_runner.rs): `cmd /C` on Windows, `$SHELL -lc` elsewhere | `SessionStart`, `Stop`, `PermissionRequest`, `SessionEnd` | Seconds, default 600. `SessionEnd` defaults to 1, maximum 3. |
| [Copilot CLI](https://docs.github.com/en/copilot/reference/hooks-configuration) | Any `*.json` in `COPILOT_HOME/hooks` or `~/.copilot/hooks` | **Verified**: `exec` with `args` starts the program with no shell | `sessionStart`, `agentStop`, `errorOccurred`, `postToolUseFailure`, `notification`, `sessionEnd` | `timeoutSec`, default 30 |
| [Gemini CLI](https://geminicli.com/docs/hooks/reference/) | `~/.gemini/settings.json` | Command string. The shell is not documented. | `SessionStart`, `AfterAgent`, `Notification`, `SessionEnd` | Milliseconds, default 60000 |
| [Aider](https://aider.chat/docs/usage/notifications.html) | `notifications_command` setting | Not documented, no payload | None. Not installed by this app. | - |
| [OpenCode](https://opencode.ai/docs/plugins/) | JavaScript or TypeScript plugins only | - | None. This app does not install code into other programs. | - |

Events that mark the start of a task, read in the same pages:

| Agent | Event | Input includes | Side effect of a hook |
| --- | --- | --- | --- |
| Claude Code | `UserPromptSubmit`, default timeout 30 seconds | The prompt | Printed text is added to the conversation |
| Codex | `UserPromptSubmit` | The prompt | Printed text is added to the conversation |
| Copilot CLI | `userPromptSubmitted` | The prompt and the working folder | Not checked |
| Gemini CLI | `BeforeAgent` | The session identifier. Other fields were not checked. | Exit code 2 blocks the turn |

No page says whether a hook must read its input. A hook that never opens it is therefore tested, not assumed. See [ADR 5](../adr/0005-hook-input.md).

Notes that change the original plan:

1. **Codex needs no TOML edit.** The legacy `notify` key holds a single program and reports only `agent-turn-complete`. `hooks.json` is JSON, allows several entries and reports more events. Codex skips new hooks until the user reviews them with `/hooks`. The installer must say so.
2. **Copilot has a user-level folder.** Toasty writes `.github/hooks/toasty.json` into the current repository. A separate file in the user folder avoids changing repositories and never edits a shared file.
3. **Gemini CLI is a legacy target.** Google announced its [transition to Antigravity CLI](https://developers.googleblog.com/en/an-important-update-transitioning-gemini-cli-to-antigravity-cli/). Accounts of the new hook format conflict, so Antigravity is not supported.
4. **Cursor is unverified.** Its hook documentation now redirects to a page about another product. Only the notification preset name is kept.
5. **Older Claude Code versions** may ignore `args` and start only the program. The command must therefore be harmless when started without arguments.

## Toasty behavior confirmed in source

| Topic | Finding in `main.cpp` | Decision |
| --- | --- | --- |
| Parent detection | Walks up to 20 ancestors and scans the whole snapshot twice per level. No creation-time check. | Build one PID index. Check creation times. |
| Command lines | Reads ancestor command lines through `NtQueryInformationProcess` and prints up to 100 characters of each with `--debug`. `DEVELOPMENT.md` documents this. The README, which most users read, does not. | Forbidden here. Agents hosted by a shared runtime such as Node cannot be identified by scanning. Hooks name their agent explicitly. |
| Name match | Any command line containing `cursor` selects the Cursor preset. | Match whole executable names only. |
| Malformed config | The Claude, Gemini and Copilot installers print a warning, then replace the file with a new one. | Refuse and change nothing. |
| Codex config | Edits TOML by lines and replaces an existing `notify` from another program. | Use `hooks.json`. |
| Backup | One `.bak`, overwritten on each run. | Timestamped, never overwritten. |
| Ownership | Install detection and uninstall treat any command containing `toasty` as their own. Only the Claude timeout repair compares the program name. | Match the exact arguments this app writes. |
| Icons | Written to a predictable name in the shared temporary folder. | Private directory, content hash, verified before use. |
| Toast text | Escapes five XML characters. Control characters make the document invalid. | Remove characters XML forbids, then escape. |
| ntfy | The title goes into an HTTP header without removing line breaks. The dry run prints the topic. | Send a JSON body. Treat the topic as a secret. |
| Update check | On by default. Compares two version components, so 0.8.1 to 0.8.2 is missed. | Off by default. Compare three components. |
| Click action | Stores a window handle and simulates input to force focus. | Not ported. |
| Tests | 622 lines of PowerShell. Arguments, presets, XML output and ntfy settings use dry runs. Claude, Codex and uninstall cases edit files in a temporary profile. No case covers malformed JSON. | Port the argument and config cases to C++ tests. |
