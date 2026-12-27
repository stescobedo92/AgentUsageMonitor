# Changes

## 1.1.0

**New**

- **Running agents.** The app shows which agents run now, since when and how sure it is: confirmed, probable or not identified. A program that only has the name of an agent is never shown as that agent. The app reads no command lines, window titles or environment variables. See [Running agents](README.md#running-agents).
- **Automatic update.** The numbers change by themselves when an agent writes its counters. **Refresh** still reads everything at once.

**Better**

- Reading is faster. A report of a small profile took 9.5 ms instead of 37 ms on the Windows test computer. A Claude Code file with 7,000 models took 16 ms instead of 509 ms.
- A hidden app uses no processor time that we could measure.
- Databases that no agent has open are read without locks, so the app leaves no helper files beside them.
- Closing the app stops a query that is still running.

**Fixed**

- Too little memory during a file check could end the app on Windows.
- One folder name with invalid characters hid all agents.
- The list of the simple Windows interface could stay frozen after a failure.
- A file that was replaced during a check was reported as unsafe instead of missing.

**Good to know**

- The Linux build needs the C++ library of GCC 14 or newer, as in Ubuntu 24.04.
- Gemini CLI and, outside Windows, Aider run inside Node or Python. They are missing or not identified in the list of running agents.
- The macOS version is built and tested automatically. Its windows have not been checked by hand.
- The packages are not signed, and the macOS apps are not notarized.

## 1.0.1

Agent icons in the Windows interface and startup instructions.

## 1.0.0

First version for Windows, Linux and macOS.
