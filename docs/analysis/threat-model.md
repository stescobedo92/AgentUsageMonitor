# Threat model for 2.0

This is the checklist for every later phase. It extends [SECURITY.md](../../SECURITY.md) and removes none of its guarantees. Each mitigation has an ID used in tests and in [EVIDENCE.md](../EVIDENCE.md).

## Assets

1. Other programs' settings: agent hook files that can run commands as the user.
2. Private agent data: conversations, prompts, titles, paths, credentials.
3. The activity history: when, how long and how much each agent worked.
4. The user's attention: false or repeated alerts lead to mistakes, such as approving a prompt.
5. The ntfy topic, which works as a password.

## Trust boundaries and attackers

| Boundary | Attacker | Out of scope |
| --- | --- | --- |
| Agent counter files | A malicious or corrupt local file | - |
| Process table | An impostor with an agent's name, PID reuse | Code already running as the user that attaches to this process |
| Hook input on stdin and arguments | Content an agent copied from an untrusted project | - |
| Event channel | Another local user, a low-integrity process, malformed frames | A normal process of the same user. It can already edit the same files. |
| Agent settings files | Malformed or unexpected content, a concurrent writer | - |
| Notification services | Markup or control characters in text | A compromised desktop session |
| Network, opt-in only | A man in the middle, a hostile server | The chosen ntfy server reading messages |

## STRIDE by component

| Component | Threat | Mitigation | ID | Phase |
| --- | --- | --- | --- | --- |
| Process engine | **S** An impostor uses an agent's name | Confirm only paths in known install locations. Probable needs the user's command or the package layout. Everything else is Unknown, without the agent's name and icon. | P1 | 6 |
| | **S** A reused PID inherits another identity | Identity is PID plus creation time. A parent must not be younger than its child. | P2 | 6 |
| | **S** A program replaces itself, removes its file, or has the path of an agent inside a container | Read the path at every search. No path means Unknown. On Linux the path must lead to the same file for this app. | P7 | 6 |
| | **T** Cyclic or very deep ancestry | Visited check and a depth cap of 32 | P3 | 6 |
| | **I** Command lines reveal prompts and secrets | Never read command lines, environment, window titles or memory. A source scan in CI rejects those APIs. | P4 | 6 |
| | **D** Thousands of processes | Linear scan, one index, a count cap, no thread per process | P5 | 6 |
| | **E** Elevated access | Limited query rights only. Access denied becomes Unknown. | P6 | 6 |
| Hook input | **T/D** Oversized, deep, duplicate or invalid JSON | 256 KiB, depth 32, event cap, duplicate rejection, one read deadline | H1 | 7 |
| | **I** Prompts, tool input or paths are stored | Allowlist of event name, session identifier and typed reason. Hash the session with a local random key. | H2 | 7 |
| | **E** A hook blocks or approves agent actions | Always exit 0 with no output, including after errors | H3 | 7 |
| Hook installer | **T** The user's settings are lost | Refuse malformed files. Preserve unknown fields. Backup, write beside the file, flush, replace. Verify that the file did not change since it was read. | I1 | 7 |
| | **E** The written command runs something else | Absolute path of this program, fixed arguments, no shell where the agent allows it. Refuse unusual characters in the path elsewhere. | I2 | 7 |
| | **T** Redirected settings path | Existing link, reparse and network path checks | I3 | 7 |
| | **R** Silent change | Never install without an explicit command. Show the exact diff first. | I4 | 7 |
| | **T** Uninstall removes other hooks | Remove only exact matches of the arguments this app writes | I5 | 7 |
| Event channel | **S** Another user or a sandbox sends events | Windows: user-only ACL, medium integrity label, no remote clients. Unix: 0700 directory, 0600 socket, peer user check. | C1 | 7 |
| | **S** A fake server collects events | First-instance flag and an owner check by the client | C2 | 7 |
| | **T** Arbitrary text in alerts | Messages carry enumerated values and numbers. The receiver writes the text. Free text exists only for the `notify` command, is capped and marked as custom. | C3 | 7 |
| | **D** Floods and stalled clients | 16 KiB frames, read deadline, bounded connections and queue, rate limit | C4 | 7 |
| Notifications | **T** Markup injection | Real escaping after removing invalid characters | N1 | 8 |
| | **D** Alert spam | Rate limit and coalescing. Permission and error alerts are never dropped silently. | N2 | 8 |
| | **T** Icon files replaced | Private directory, content hash checked before use | N3 | 8 |
| | **I** Data on the lock screen | No paths, project names or messages in the text | N4 | 8 |
| Network options | **I** Data leaves without consent | Off by default, explained before enabling, generic text only | W1 | 8 |
| | **T/I** Interception | HTTPS with certificate checks. No redirects. Five-second limit. | W2 | 8 |
| | **I** The topic leaks | Never printed, logged or shown in pictures | W3 | 8 |
| History | **I** Reveals work patterns | Private directory, no text fields from payloads, 90-day retention | D1 | 9 |
| | **T** A hostile database file | Defensive settings, prepared statements, integrity and schema version checks | D2 | 9 |
| | **R** Deletion leaves data behind | `secure_delete`, checkpoint and vacuum. Test the raw bytes. | D3 | 9 |
| Delta engine | **T** False precision | Unavailable or agent-level labels for resets, stale caches and concurrent sessions | U1 | 9 |

## Existing guarantees that must keep passing

No telemetry or upload, no account login, no agent program execution, no shell, hardened local file checks, JSON and SQLite caps, loader restrictions, pinned and hashed inputs, verified archives. Their original tests stay in the suite.

## Finding from the local review

Windows starts a program at the lower of the user's integrity level and the label of its file. A build folder with an inherited Low label therefore produces an app that cannot reach the taskbar or write to the profile, and the app only reports that the tray is unavailable. The redesign must detect this case and explain it (C1 also depends on it).
