# Agent Usage Monitor

Extract the entire archive before launching the app. All counters come from the local account on this device.

| System | Launch | Requirements |
| --- | --- | --- |
| Windows x64 | Run `AgentUsageMonitor.exe` with the bootstrap DLL beside it. | Microsoft Visual C++ x64 runtime. Windows App Runtime 2.7.2 or later in the 2.x family (x64) enables WinUI 3. The app falls back to Windows common controls if runtime initialization fails. |
| Linux x64 | Run `./AgentUsageMonitor` in a graphical session. | A compatible Linux distribution with GTK 4.6 or later, GLib, glibc 2.38 or later and the libstdc++ of GCC 14 or later, such as Ubuntu 24.04. Builds using system SQLite also require its shared library. |
| macOS | Open `AgentUsageMonitor.app`. | A matching CPU and macOS version. The development bundle has no Developer ID signature or notarization. Gatekeeper may block it. |

Select the icon in the notification area or menu bar to see the compact view. The menu also offers **Show usage**, **Open window** and **Exit** (**Quit** on macOS). Some Linux desktops only show the menu. If no tray is available, use the full window. Closing it then exits the app. This app does not register itself to launch at login.

**Live agents** lists the agents that run now, with their process identifier and running time. It is updated every 2 to 6 seconds while a window is visible.

| Label | Meaning |
| --- | --- |
| Confirmed | The program runs from a known install location of the agent. |
| Probable | Your command starts this program, or its folder looks like the agent's package. |
| Not identified | Only the name matches. It can be any program. |

Several processes of one agent count as one when they started each other. Gemini CLI and Aider run inside Node.js and Python, so they can be missing or not identified. The running time is unavailable when the clock was set back after the start.

On Windows with WinUI, select an agent header to toggle its details. Use Tab or Shift+Tab to move focus and Space or Enter to toggle. Each card keeps its state while the app runs. The numbers update by themselves when an agent writes new counters. On Windows this can take up to 30 seconds while the agent keeps its database open. Use **Refresh** to read everything at once. **Sources and limits** explains coverage.

Codex shows a sum of stored thread token counts. Claude Code shows cached totals by category. OpenCode shows stored session counters by category. Gemini CLI, GitHub Copilot CLI and Aider have executable detection only. **Data only** means the executable was not found. **Partial** indicates missing measurements. **Unavailable** means no reliable value can be shown. An explicit zero from the Claude Code cache can be displayed. SQLite default zeros are omitted.

Stored data may include forks, archived work, overlapping token categories or stale caches. Deleted sessions may be missing. Do not add these figures together or use them to infer bills or remaining quota. The monitor does not run agent commands, request credentials, read conversation logs or send usage to a service.
