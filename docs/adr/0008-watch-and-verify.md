# 8. Watch the files, then verify with cheap checks

**Status.** Accepted, 2026-12-26.

**Context.** Version 1.0.1 read and parsed every source on each click and could not notice a change by itself. The interface also asked every 60 ms whether a read had finished.

Two facts decided the design. Both were measured with small programs:

- On Windows, `FindFirstChangeNotificationW` gave no event within 8 seconds while another program kept writing to an open file. The event came when the file was closed. File times read through a new handle were correct at once.
- A commit can reuse an old part of an SQLite write-ahead log. Then neither the database nor the log changes its size.

**Decision**

- One background thread waits for a change, a request or a time limit. The interface has no timer.
- A change event is only a hint. The thread then compares the state of each source: volume, file number, size and both change times. For databases it also compares the counters that SQLite keeps in the file header and in the log index.
- A source is parsed only if its state changed. A state counts as reliable only when the last change is more than 2 seconds old, because file times can be coarse.
- Without events the checks go from every 2 seconds to every 30 seconds. After a check the thread rests 50 times the processor time that it used, but at most 30 seconds. Waiting does not count as work.
- **Refresh** ignores everything remembered and reads all sources again.
- The interface receives a report only when its content changed or when the user asked for one. It then changes only the values that differ.
- A write-ahead-log database that no program has open is read with SQLite's `immutable` option. The read starts when the last change is more than 2 seconds old, and its result counts only if the state is the same afterwards. Otherwise the normal, locked read follows. This way the app leaves no helper files in the folder of an agent that is not running.

**Privacy.** The app watches only the folders that directly contain a counter file, never their subfolders. It drops the file names that Linux sends with an event. Windows and the kqueue version receive none.

**Alternatives**

- *Events only.* Misses open files on Windows.
- *Polling only.* Either slow to react or never idle.
- *A lock-free read at once.* An independent review showed that it can accept a wrong total on file systems with one-second times. With such times, 991 of 42,281 reads during constant writing were wrong. After the 2-second rule there were none.
- *`ReadDirectoryChangesW`.* Has the same delay for open files and also delivers file names.
- *FSEvents on macOS.* Always covers subfolders. Below `~/.claude` that would deliver the names of the user's projects. `kqueue` reports single files and folders without names.
- *`PRAGMA data_version`.* Needs a connection that stays open in the folder of the agent.

**Consequences.** On Windows a change in an open database can take up to 30 seconds to appear after a quiet period, and about 2 seconds during activity. **Refresh** shows it at once, or after about 2 seconds if the agent has just closed its database.

The app does not watch removable drives, because an open folder would prevent their removal. On Windows, a watched folder can be renamed but the folders above it cannot while the app runs. The kqueue version was tested on Linux with a compatibility library, not on a Mac.
