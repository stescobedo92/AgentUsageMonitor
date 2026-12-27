# 9. Look for running agents only while a window is visible

**Status.** Accepted, 2026-12-26.

**Context.** No supported system tells an ordinary user about new processes. The list must be read again and again. On the reference computer one Windows list of about 610 programs takes 8 to 18 ms of processor time in different sessions. On Linux about 300 programs take 0.6 ms.

**Decision.** One background thread reads the list, and only while the window or the panel is visible. The first search follows at once. The next ones come after 2 seconds, then 4, then 6, and after 2 again when an agent starts or ends. The thread rests at least 50 times as long as it worked. Hidden, it waits without any timer.

**Alternatives**

- *Compare the identifiers first.* `EnumProcesses` takes only 0.08 ms. But programs started or ended in all 20 of 20 measured intervals of 2 seconds, so the full list would be read anyway.
- *Ask Windows for the name of each new program.* It would avoid the list, but it needs the path of every program.
- *Event Tracing for Windows, the Linux process connector or Endpoint Security.* They need administrator rights or a special permission.
- *Search all the time.* It would cost up to 1% of a processor while nobody looks. The events of phase 7 come from hooks and do not need it.

**Consequences**

- A visible window costs 2.1 ms of processor time per second on Windows and 0.5 ms with GTK. A hidden one costs nothing that can be measured.
- An agent that starts and ends between two searches is not shown.
- An agent can be shown up to 6 seconds late.
- GTK does not tell on every desktop that a window is minimized. The search then continues.
