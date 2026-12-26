# 1. Layers inside one library

**Status.** Accepted, 2026-12-26.

**Context.** Version 2 adds process detection, hooks, notifications, history and a command line. In 1.0.1 all files share one folder, so nothing stops a reader from depending on the interface.

**Decision.** Keep one static library, `aum_core`, and two programs. Sort the source by layer. Each layer includes only the layers below it, as listed in `tools/check_layers.py`. The same tool rejects calls that start programs, read private data of other processes, control them, ask for privileges or use the network. It runs with the Python tests.

**Alternatives**

- *One library per layer.* The linker does not detect a wrong include, so it adds build files without enforcing the rule.
- *C++ modules.* They could enforce it, but module support still differs between the three toolchains. Phase 3 records the evidence.
- *Plugins.* A plugin interface adds an attack surface and no benefit for a fixed set of agents.

**Consequences.** The rule is checked in every test run. The check finds names, not behavior, so a review is still required.
