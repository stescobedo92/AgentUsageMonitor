"""Check include direction and forbidden system calls in the application source.

This is a review aid. It finds names, not behavior, so it cannot prove their absence.
"""

from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[1] / "AgentUsageMonitor"
SOURCES = {".cpp", ".h", ".mm"}

# Each layer may include itself and the layers listed here.
SERVICES = {"collectors", "process", "hooks", "notify", "history", "ipc"}
LAYERS = {
    "core": set(),
    "platform": {"core"},
    **{name: {"core", "platform"} for name in SERVICES},
    "cli": {"core", "platform"} | SERVICES,
    "ui": {"core", "platform"} | SERVICES,
}

CALL = r"\b(?:{})\s*\("
FORBIDDEN = {
    "starts a program or shell": CALL.format(
        r"system|_wsystem|popen|_w?popen|CreateProcess\w*|ShellExecute\w*|WinExec|_w?spawn\w+|_w?exec[lv]\w*"
        r"|exec[lv]\w*|posix_spawnp?|v?fork|g_spawn\w*|g_app_info_launch\w*|g_subprocess\w*|gtk_show_uri\w*")
        + r"|\bNSTask\b|\bNSAppleScript\b",
    "reads private data of another process": r"\bNtQueryInformationProcess\b|\bReadProcessMemory\b|\bKERN_PROCARGS2?\b"
        r"|\bWin32_Process\b|\bprocess_vm_readv\b|\bGetWindowText\w*|\bInternalGetWindowText\b|\bWM_GETTEXT\b"
        r"|\bCGWindowListCopyWindowInfo\b|\btask_for_pid\b|\bPROC_PID\w*VNODEPATHINFO\b"
        r"|\bPROCESS_(?:VM_\w+|ALL_ACCESS|QUERY_INFORMATION|DUP_HANDLE)\b"
        r"|[\"/](?:cmdline|environ|mem|maps|smaps|cwd|fd)\"",
    "changes or controls another process": CALL.format(
        r"TerminateProcess|WriteProcessMemory|CreateRemoteThread\w*|SetWindowsHookEx\w*|ptrace|kill|SendInput"),
    "asks for more privileges": r"\brunas\b|\brequireAdministrator\b|\bhighestAvailable\b|\bSeDebugPrivilege\b"
        r"|\bAdjustTokenPrivileges\b|\bAuthorizationExecuteWithPrivileges\b",
    "uses the network": r"\bWinHttp\w+|\bInternetOpen\w*|\bNSURLSession\b|\bcurl_easy\w*|\bSoupSession\b|\bAF_INET6?\b",
}
# Reviewed exceptions, each limited to one file.
ALLOWED = {}

COMMENT = re.compile(r'("(?:\\.|[^"\\\n])*")|//[^\n]*|/\*.*?\*/', re.DOTALL)
INCLUDE = re.compile(r'^\s*#\s*(?:include|import)\s*"([^"]+)"', re.MULTILINE)


def check(root=ROOT):
    problems = []
    for path in sorted(root.rglob("*")):
        if path.suffix not in SOURCES:
            continue
        name = path.relative_to(root)
        layer = name.parts[0]
        if layer not in LAYERS or len(name.parts) < 2:
            problems.append(f"{name.as_posix()}: outside the known layers")
            continue
        code = COMMENT.sub(lambda match: match[1] or " ", path.read_text(encoding="utf-8"))
        for include in INCLUDE.findall(code):
            target = include.split("/")[0]
            if "/" not in include:
                valid = (path.parent / include).is_file()
            else:
                valid = (root / include).is_file() and (target == layer or target in LAYERS[layer])
                # Interface code of one platform never reaches into another.
                parts = include.split("/")
                if valid and target == "ui" and len(parts) > 2:
                    valid = len(name.parts) > 2 and parts[1] == name.parts[1]
            if not valid:
                problems.append(f"{name.as_posix()}: must not include {include}")
        for reason, pattern in FORBIDDEN.items():
            if name.as_posix() in ALLOWED.get(reason, ()):
                continue
            for match in re.finditer(pattern, code):
                line = code.count("\n", 0, match.start()) + 1
                problems.append(f"{name.as_posix()}: {reason}, near line {line}: {match[0].strip()}")
    return problems


if __name__ == "__main__":
    found = check()
    print("\n".join(found), file=sys.stderr)
    print(f"{len(found)} layer problems", file=sys.stderr)
    sys.exit(bool(found))
