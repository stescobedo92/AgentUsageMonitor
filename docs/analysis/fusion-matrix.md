# Fusion matrix

AUM is AgentUsageMonitor 1.0.1. See [upstream facts](upstream-facts.md) for sources. Value and risk are judgments on a low, medium, high scale.

| Capability | AUM | Toasty | Fused design | Value | Risk | Phase |
| --- | --- | --- | --- | --- | --- | --- |
| Installed agents | Yes, file metadata on PATH and known folders | Checks config folders | Keep AUM's detection unchanged | Medium | Low | 2 |
| Running agents | No | Ancestors only | Poll the process table, match whole executable names, show a confidence level | High | Medium: impostors, PID reuse | 6 |
| Parent attribution | No | Yes, also reads command lines | One indexed snapshot with creation times. A hint for title and icon, never authorization. | Medium | Medium | 6 |
| Hook events | No | A fixed message at the end of a task | Normalize seven event kinds. Keep the kind, agent, time and a hashed session. Drop everything else. | High | High: hostile payloads | 7 |
| Hook installer | No | Yes, can overwrite malformed files | Dry-run diff, backup, atomic replace, exact ownership match | High | High: writes to other programs' settings | 7 |
| Event channel | No | No, each call stands alone | Per-user pipe or socket with size caps and peer checks. The CLI notifies by itself when the app is closed. | High | High: local spoofing | 7 |
| Command line | No | Yes | Separate console program with Toasty's commands and JSON status | Medium | Medium | 7 |
| Native notifications | No | Windows only | Windows toast, freedesktop D-Bus, macOS UserNotifications behind one interface | High | Medium: markup injection | 8 |
| Presets and icons | Vector icons in WinUI | PNG files in the temporary folder | One registry. Icons rendered to a private, hash-verified cache. | Medium | Low | 8 |
| Usage delta | No | No | Counter difference between start and end events with a stated reason when it cannot be measured | High for Codex, low for Claude Code | High: false precision | 9 |
| Timeline and history | No | No | Own SQLite database, 90-day retention, real deletion | High | Medium: new personal data at rest | 9 |
| Budgets and alerts | No | No | Daily and weekly limits on measured deltas, one alert per threshold and period | Medium | Low | 9 |
| ntfy push | No | On when a variable is set | Off by default. Generic text only. | Low | High: data leaves the machine | 8 |
| Update check | No | On by default | Off by default, link only | Low | Medium | 8 |
| Click to focus the terminal | No | Yes, simulates input | Clicking opens this app instead | Low | High | Rejected |

## What the fusion can honestly promise

- **Codex:** state, duration and a measured token delta.
- **OpenCode:** state from the process table and a delta when its stored counters change. No events, because it offers plugins only.
- **Claude Code:** state, events and duration. The token delta is normally unavailable because its cache is not updated per task and conversations are off limits.
- **Gemini CLI and Copilot CLI:** events and duration. No token counters.
- **Aider:** process state only.

The example in the original brief, a Claude Code notification with input and output deltas, cannot be produced without reading transcripts or enabling telemetry. The stricter privacy rule applies. The notification states the duration and says that the token count is unavailable.
