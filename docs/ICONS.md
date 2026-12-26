# Agent icons

The WinUI 3 panel and full report use the same embedded [vector templates](../AgentUsageMonitor/ui/windows/agent-icons.xaml). Each card has its own visual. The icons are decorative, so the agent name and status remain available as text. Unknown agents retain a generic terminal icon. The app reads no icons from agent installations or the network.

The following source paths were converted to WinUI geometry in a 24-unit view box. The monochrome marks follow the Windows theme.

| Agent | Artwork |
| --- | --- |
| Codex | [LobeHub Codex](https://github.com/lobehub/lobe-icons/blob/c71762f85b4eb965f369de91a1063cd5cebbd623/packages/static-svg/icons/codex-color.svg) |
| Claude Code | [LobeHub Claude Code](https://github.com/lobehub/lobe-icons/blob/c71762f85b4eb965f369de91a1063cd5cebbd623/packages/static-svg/icons/claudecode-color.svg) |
| OpenCode | [OpenCode Mark](https://github.com/anomalyco/opencode/blob/77c67c695f32fdee43136af48a713af524e00d9f/packages/ui/src/components/logo.tsx) |
| Gemini CLI | [LobeHub Gemini CLI](https://github.com/lobehub/lobe-icons/blob/c71762f85b4eb965f369de91a1063cd5cebbd623/packages/static-svg/icons/geminicli-color.svg) |
| GitHub Copilot CLI | [LobeHub GitHub Copilot](https://github.com/lobehub/lobe-icons/blob/c71762f85b4eb965f369de91a1063cd5cebbd623/packages/static-svg/icons/githubcopilot.svg) |

The embedded XAML includes the MIT license and copyright notices from [LobeHub](https://github.com/lobehub/lobe-icons/blob/c71762f85b4eb965f369de91a1063cd5cebbd623/LICENSE) and [OpenCode](https://github.com/anomalyco/opencode/blob/77c67c695f32fdee43136af48a713af524e00d9f/LICENSE). Product names and marks belong to their respective owners. Their use identifies supported agents and does not imply endorsement.

The application's own tray icon is defined in [icon.h](../AgentUsageMonitor/ui/icon.h). macOS uses a native menu bar symbol. The Win32 fallback, GTK and AppKit reports keep their native text headings.
