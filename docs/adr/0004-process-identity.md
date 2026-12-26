# 4. Identify processes without command lines

**Status.** Accepted, 2026-12-26.

**Context.** Several agents can run inside a shared runtime such as Node. Toasty reads command lines to tell them apart. A command line can contain a prompt or a secret.

**Decision.** Read only the name, identifiers, creation time, executable path, CPU time and memory size. A process has the identity (identifier, creation time). The app reports one of three levels:

- **Confirmed.** The executable name matches and its path is inside a known install location of that agent.
- **Probable.** Only the name matches.
- **Unknown.** The name matches but the path cannot be read.

Runtimes such as Node are never guessed. A hook states its agent in fixed arguments.

**Alternatives**

- *Read the command line and discard it.* It would still be copied into this process, and the guarantee would be harder to check.
- *Use the window title.* It can contain a path or a prompt.

**Consequences.** An agent hosted by a shared runtime appears only after its hooks are installed.
