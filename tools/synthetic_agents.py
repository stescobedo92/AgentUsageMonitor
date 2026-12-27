"""Run harmless programs with the names of agents, for tests and pictures.

Each one is a copy of tests/waiting_program.cpp, which only waits for its input to end.
As a command, it runs until its own input ends. Start the monitor with AUM_TEST_ROOT set
to a parent process, so that it ignores the real agents of the computer.
"""

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys

SUFFIX = ".exe" if os.name == "nt" else ""


class Agents:
    """Use as a context manager. All programs end with it."""

    def __init__(self, program, home, codex_home, only=None):
        home, codex_home = Path(home), Path(codex_home)
        # Two programs of one agent, in the folders of the official installers
        if os.name == "nt":
            claude = self.install(program, home / ".local" / "bin" / "claude.exe")
        else:
            version = self.install(program, home / ".local" / "share" / "claude" / "versions" / "2.1.0")
            claude = home / ".local" / "bin" / "claude"
            claude.parent.mkdir(parents=True, exist_ok=True)
            claude.symlink_to(version)
        commands = {"claude": [claude, claude]}
        if only is None:
            releases = codex_home / "packages" / "standalone" / "releases"
            commands["codex"] = [self.install(program, releases / "1.0" / "bin" / f"codex{SUFFIX}")]
            # A package in an unknown folder
            package = home / "tools" / "node_modules" / "opencode-ai"
            commands["opencode"] = [self.install(program, package / "bin" / f"opencode{SUFFIX}")]
            # Only the name of an agent
            commands["copilot"] = [self.install(program, home / "downloads" / f"copilot{SUFFIX}")]
        self.commands = commands
        self.running = []

    @staticmethod
    def install(program, target):
        target.parent.mkdir(parents=True)
        shutil.copyfile(program, target)
        target.chmod(0o755)
        return target

    def __enter__(self):
        read, self.input = os.pipe()
        try:
            for command in self.commands.values():
                self.running.append(subprocess.Popen([str(part) for part in command], stdin=read))
        finally:
            os.close(read)
        return self

    def __exit__(self, *_):
        os.close(self.input)
        for process in self.running:
            process.wait(10)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("program", type=Path, help="the built waiting_program")
    parser.add_argument("--home", type=Path, required=True, help="synthetic profile folder of the monitor")
    parser.add_argument("--codex-home", type=Path, required=True)
    parser.add_argument("--only", choices=["claude"])
    options = parser.parse_args()
    with Agents(options.program.resolve(strict=True), options.home, options.codex_home, options.only):
        print("Running", flush=True)
        sys.stdin.buffer.read()
