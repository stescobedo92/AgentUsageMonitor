# Architecture

Two programs share one library. The desktop app shows the state. The `aum` command receives events from agent hooks. Parts marked *planned* arrive in the phase given in the [redesign log](REDESIGN-LOG.md).

```mermaid
flowchart TD
    subgraph programs [Programs]
        ui["ui: desktop app per platform"]
        cli["cli: aum command (planned, phase 7)"]
    end
    subgraph services [Services]
        collectors["collectors: local counters"]
        process["process: running agents"]
        hooks["hooks: payloads and installer (planned, phase 7)"]
        ipc["ipc: private channel (planned, phase 7)"]
        notify["notify: native alerts (planned, phase 8)"]
        history["history: events and budgets (planned, phase 9)"]
    end
    platform["platform: safe files and system handles"]
    core["core: types without input or output"]
    ui --> services
    cli --> services
    services --> platform
    platform --> core
```

## Rules

- Dependencies point downward. Services do not include each other. A program connects them.
- `core` has no input or output. Files are opened only through `platform`.
- Interface code never parses files. Readers know nothing about notifications.
- Agents, events, metrics and results cross layers as types, not text.
- No layer starts a program, uses a shell or reads another process's command line, environment, windows or memory.

`tools/check_layers.py` checks the include direction and these calls in every Python test run. See [ADR 1](adr/0001-layers.md).

## Error policy

| Situation | Handling |
| --- | --- |
| Expected: missing, locked, unsafe or malformed data | A typed result that the interface can explain |
| Out of memory or a broken system call | An exception, caught at a thread, callback or program boundary |

Each public function states its error policy, cost and thread safety in its header. The [error handling policy](ERROR-HANDLING.md) has the rules and guarantees. The [complexity budget](analysis/complexity-budget.md) has the limits for cost.

## Threads

The interface thread never reads files. `Updates` owns one background thread, which waits for a file change, a request or a time limit. It then reads the changed sources and passes a finished value back. `LiveAgents` owns a second thread, which looks for running agents while a window is visible and otherwise waits. The interface has no timer. Each thread shares only its pending request and its newest result with the interface, behind one lock. Closing the app asks both threads to stop and waits for them.

## Decisions

1. [Layers inside one library](adr/0001-layers.md)
2. [A separate console program for hooks](adr/0002-separate-command.md)
3. [Token deltas state what was measured](adr/0003-honest-deltas.md)
4. [Identify processes without command lines](adr/0004-process-identity.md)
5. [What a hook may read](adr/0005-hook-input.md)
6. [C++23 as the common language level](adr/0006-cxx23.md)
7. [One owner per resource and one failure boundary](adr/0007-ownership-and-failures.md)
8. [Watch the files, then verify with cheap checks](adr/0008-watch-and-verify.md)
9. [Look for running agents only while a window is visible](adr/0009-search-while-visible.md)
