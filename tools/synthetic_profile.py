"""Create an isolated profile with invented counters for tests and screenshots.

Every value is synthetic. The target must be a new or empty directory so a real
profile can never be overwritten. Prints the environment that selects it.
"""

import argparse
import json
from pathlib import Path
import sqlite3
import sys

SCENARIOS = ("full", "partial", "unavailable", "empty")
AGENTS = ("codex", "claude", "opencode", "gemini", "copilot", "aider")
OPENCODE = "tokens_input, tokens_output, tokens_reasoning, tokens_cache_read, tokens_cache_write"


def write_claude(root, sessions=42, scale=1, partial=False):
    models = {
        "sample-large": {"inputTokens": 1204330 * scale, "outputTokens": 318450 * scale,
                         "cacheReadInputTokens": 9120400 * scale, "cacheCreationInputTokens": 742100 * scale,
                         "webSearchRequests": 12},
        "sample-small": {"inputTokens": 88210, "outputTokens": 20975, "cacheReadInputTokens": 401200,
                         "cacheCreationInputTokens": 51300, "webSearchRequests": 0},
    }
    if partial:
        # A category missing from one model must not be shown as a total.
        del models["sample-small"]["outputTokens"]
    document = {"version": 2, "lastComputedDate": "2026-01-15", "modelUsage": models,
                "totalSessions": sessions, "totalMessages": 1873}
    (root / "stats-cache.json").write_text(json.dumps(document), encoding="utf-8")


def write_codex(root, totals=(182400, 96310, 1204877)):
    with sqlite3.connect(root / "state_5.sqlite") as database:
        database.execute("CREATE TABLE threads(tokens_used INTEGER NOT NULL DEFAULT 0)")
        database.executemany("INSERT INTO threads VALUES(?)", [(value,) for value in totals])
    database.close()


def write_opencode(root):
    directory = root / "opencode"
    directory.mkdir()
    with sqlite3.connect(directory / "opencode.db") as database:
        database.execute(f"CREATE TABLE session({OPENCODE})")
        database.executemany("INSERT INTO session VALUES(?,?,?,?,?)",
                             [(48210, 11930, 2210, 302100, 18800), (15120, 4075, 640, 88900, 5120)])
    database.close()


def update(root):
    """Change the counters of a full profile as if its agents had worked."""
    write_claude(root, sessions=43, scale=2)
    with sqlite3.connect(root / "state_5.sqlite") as database:
        database.execute("INSERT INTO threads VALUES(20500)")
    database.close()


def create(root, scenario):
    root.mkdir(parents=True, exist_ok=True)
    if any(root.iterdir()):
        raise ValueError("The profile directory must be empty")
    if scenario == "empty":
        return
    if scenario == "unavailable":
        # Malformed, incompatible and partial sources next to agents without any source.
        (root / "stats-cache.json").write_text("not json", encoding="utf-8")
        with sqlite3.connect(root / "state_5.sqlite") as database:
            database.execute("CREATE TABLE threads(other INTEGER)")
        database.close()
    else:
        write_claude(root, partial=scenario == "partial")
        write_codex(root)
        write_opencode(root)
    commands = root / "bin"
    commands.mkdir()
    # Without its command, an agent with stored counters is labeled as data only.
    for name in [item for item in AGENTS if scenario != "partial" or item != "opencode"]:
        # Detection reads metadata only. These files are never executed.
        for suffix in (".cmd", ""):
            shim = commands / (name + suffix)
            shim.write_text("exit 1\n", encoding="ascii")
            shim.chmod(0o755)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--scenario", choices=SCENARIOS, default="full")
    parser.add_argument("--update", action="store_true", help="change the counters of an existing full profile")
    options = parser.parse_args()
    target = options.directory.absolute()
    if options.update:
        if not (target / "bin" / "codex").is_file():
            sys.exit("Only a profile created by this script can be updated")
        update(target)
        sys.exit()
    try:
        create(target, options.scenario)
    except (ValueError, OSError) as error:
        sys.exit(str(error))
    for variable in ("CODEX_HOME", "CODEX_SQLITE_HOME", "CLAUDE_CONFIG_DIR", "XDG_DATA_HOME"):
        print(f"{variable}={target}")
    print(f"PATH={target / 'bin'}")
