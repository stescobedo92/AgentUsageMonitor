# 5. What a hook may read

**Status.** Accepted, 2026-12-26.

**Context.** Agents pass a JSON object to each hook. Depending on the event it contains the prompt, the last answer, tool input and local paths. A task's duration needs a start, and the only start event is the submission of a prompt.

**Decision**

- The agent and the event come from fixed arguments that the installer writes, not from the payload.
- The hook for a submitted prompt never opens standard input. Its session is found through the parent process.
- Other hooks read at most 256 KiB with a streaming parser. It keeps the session identifier and one reason from a fixed list. All other values are dropped while parsing.
- The session identifier is hashed with a random key stored on this computer.
- A hook always exits with 0 and prints nothing, so it cannot block, approve or add context.

**Alternatives**

- *Never read input.* It is the most private choice, but one Codex process can host several sessions that only the payload tells apart.
- *Parse the prompt event and drop the prompt.* The prompt would still pass through this process.
- *Measure from the end of the previous task.* That includes the time the person spent thinking.

**Consequences.** When one process hosts several sessions that start at the same time, the duration is unavailable instead of guessed.
