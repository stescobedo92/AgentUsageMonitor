"""Compare benchmark results and a measured app with the limits in benchmarks/budget.json.

python tools/check_budget.py <usage_benchmark> [--app <measure_app.json> --interface winui]

Run it on an idle computer. A family of sizes also fails when its time grows much faster
than its input, which reveals a quadratic path without depending on the computer.
"""

import argparse
from collections import defaultdict
import json
import math
from pathlib import Path
import subprocess
import sys

LIMITS = Path(__file__).resolve().parents[1] / "benchmarks" / "budget.json"
MILLISECONDS = {"ns": 1e-6, "us": 1e-3, "ms": 1, "s": 1e3}


def medians(document):
    """Map each benchmark, such as codexRows/1000, to its median in milliseconds."""
    found = {}
    for entry in document["benchmarks"]:
        if entry.get("error_occurred"):
            raise ValueError(f"{entry['name']} failed: {entry.get('error_message', 'no reason given')}")
        if entry.get("aggregate_name") == "median":
            found[entry["run_name"]] = entry["real_time"] * MILLISECONDS[entry["time_unit"]]
    return found


def growth(times):
    """Return the exponent k of time = size^k between the two largest sizes of each family."""
    families = defaultdict(list)
    for name, time in times.items():
        family, _, size = name.partition("/")
        if size:
            families[family].append((int(size), time))
    exponents = {}
    for family, points in families.items():
        if len(points) > 1:
            (small, before), (large, after) = sorted(points)[-2:]
            exponents[family] = math.log(after / before) / math.log(large / small)
    return exponents


def evaluate(limits, platform, times):
    """Yield (name, measured, limit, unit). A missing benchmark has no measured value."""
    for name, by_platform in limits["benchmarks"].items():
        yield name, times.get(name), by_platform[platform], "ms"
    for family, exponent in sorted(growth(times).items()):
        yield f"growth of {family}", exponent, limits["growth"].get(family, limits["growth"]["default"]), "exponent"


def evaluate_app(limits, interface, measured):
    values = {"executable_bytes": measured["executable_bytes"], "startup_ms": measured["startup_ms"]["median"],
              "private_mib": measured["at_rest"]["private_mib"]}
    if "cpu_ms" in measured["idle"]:
        values["idle_cpu_ms_per_s"] = measured["idle"]["cpu_ms"] / measured["idle_seconds"]
    if "cpu_ms" in measured.get("visible", {}):
        values["visible_cpu_ms_per_s"] = measured["visible"]["cpu_ms"] / measured["idle_seconds"]
    for name, limit in limits["app"][interface].items():
        if name in values:
            yield f"{interface} {name}", values[name], limit, ""


def report(results):
    """Print a table and return whether every value is within its limit."""
    passed = True
    print(f"{'Budget':<36}{'Measured':>12}{'Limit':>12}  Result")
    for name, value, limit, unit in results:
        ok = value is not None and value <= limit
        passed = passed and ok
        shown = "missing" if value is None else f"{value:.3g}" if value < 1000 else f"{value:.0f}"
        print(f"{name:<36}{shown:>12}{limit:>12g}  {'ok' if ok else 'OVER'}  {unit}".rstrip())
    return passed


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("benchmark", type=Path)
    parser.add_argument("--app", type=Path, help="output of tools/measure_app.py")
    parser.add_argument("--interface", choices=("winui", "classic", "gtk"))
    options = parser.parse_args()
    limits = json.loads(LIMITS.read_text(encoding="utf-8"))
    platform = "windows" if sys.platform == "win32" else "linux"
    output = subprocess.run([str(options.benchmark), "--benchmark_format=json", "--benchmark_min_time=0.1s",
                             "--benchmark_repetitions=3", "--benchmark_report_aggregates_only=true"],
                            check=True, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL).stdout
    results = list(evaluate(limits, platform, medians(json.loads(output))))
    if options.app:
        measured = json.loads(options.app.read_text(encoding="utf-8-sig"))
        results += evaluate_app(limits, options.interface, measured)
    return 0 if report(results) else 1


if __name__ == "__main__":
    sys.exit(main())
