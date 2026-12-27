# 4. Identify processes without command lines

**Status.** Accepted, 2026-12-26. Levels refined with the implementation, same day.

**Context.** Several agents can run inside a shared runtime such as Node. Toasty reads command lines to tell them apart. A command line can contain a prompt or a secret.

**Decision.** Read only the name, identifiers and creation time of every program, and the path of those with the name of an agent or a name that says nothing, such as `MainThread`. CPU time and memory size are not read, because no view needs them. A process has the identity (identifier, creation time). The app reports one of three levels:

- **Confirmed.** The path is inside a [known install location](../analysis/install-locations.md) of the agent with that name.
- **Probable.** The program is the one that the user's command starts, or its folder has the layout of the agent's package.
- **Unknown.** Only the name matches, or the system does not tell the path. The interface shows *Program named "claude"*, *Not identified* and the reason, without the icon of the agent and outside the number of running agents.

Runtimes such as Node are never guessed. A hook states its agent in fixed arguments.

The path is read again at every search, because a program can replace itself and keep its identity. On Linux a path counts only if it leads to the same file for this app, or if the file was removed from a folder of the same mount. Otherwise a container could have its own file with the path of an agent. Comparing the mount namespaces is not enough: a program outside can be started from the file system of a container.

Processes of the same agent that start each other form one instance. Its level is that of the oldest process, which is the one shown.

**Alternatives**

- *Read the command line and discard it.* It would still be copied into this process, and the guarantee would be harder to check.
- *Use the window title.* It can contain a path or a prompt.
- *Show every program with a matching name as probable.* An impostor would look like the agent. This was the first version of this decision.
- *Accept a script agent when its command is installed and the program is its runtime.* Any Python script can have the name `aider`. An independent review showed it.
- *Check the signature of the program.* Only some agents are signed, the check needs much more time, and on Linux there is none.

**Consequences**

- An agent hosted by a shared runtime appears only after its hooks are installed.
- The levels describe the location, not the content. A program that can write to the user's install folders can replace the agent itself, and the app cannot notice that.
- A program that denies access to its path is not identified, also when it is the real agent.
- On Windows and macOS the times come from the clock. After the clock is set back, the running time of older programs is unavailable. After it is set forward, their running time is too long.
- On macOS the programs of other users are not listed.
- A new way to install an agent needs a new entry. Until then the agent is shown as probable or unknown.
