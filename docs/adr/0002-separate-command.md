# 2. A separate console program for hooks

**Status.** Accepted, 2026-12-26.

**Context.** Agents start a program for each event. It must finish quickly, print status for people and work when the desktop app is closed.

**Decision.** Build a console program, `aum`, next to the desktop app. It validates the event and sends it over a private local channel. When no app is listening it shows the notification itself.

**Alternatives**

- *Start the desktop app with arguments.* A Windows GUI program cannot print to its console reliably, and loading WinUI takes about 120 ms per event.
- *Write events to a watched folder.* Any program could add files, partial files need handling and events would stay on disk.
- *A local web server.* It opens a port that websites and other users can reach.

**Consequences.** Packages contain a second executable. The channel needs its own access control, limits and tests (threats C1 to C4).
