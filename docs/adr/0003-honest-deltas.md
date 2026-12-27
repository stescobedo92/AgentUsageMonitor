# 3. Token deltas state what was measured

**Status.** Accepted, 2026-12-26.

**Context.** The brief asks for the tokens used by each finished task. [Upstream facts](../analysis/upstream-facts.md) show that only some agents update a readable counter during a task.

**Decision.** A delta is the difference between two readings of the same local counter. It carries one of these results:

| Result | Meaning |
| --- | --- |
| Measured | The counter changed and no other session of that agent was active |
| Shared | The counter changed while several sessions were active. Shown for the agent, not for the task. |
| Unavailable | The counter did not change in time, went backwards, was replaced or is not supported. The reason is shown. |

An unchanged counter is never shown as zero.

**Alternatives**

- *Read transcripts.* They contain per-message usage, but reading conversations is forbidden.
- *Estimate from duration or text length.* An estimate is not a measurement.
- *Enable Claude Code's telemetry exporter.* It provides real counters but changes the user's agent environment. Left to the owner.

**Consequences.** Claude Code notifications normally show the duration and "Tokens unavailable".
