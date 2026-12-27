import contextlib
import importlib.util
import io
import json
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("check_budget", ROOT / "tools" / "check_budget.py")
budget = importlib.util.module_from_spec(spec)
spec.loader.exec_module(budget)


def document(times):
    return {"benchmarks": [{"name": f"{name}_median", "run_name": name, "aggregate_name": "median",
                            "real_time": time, "time_unit": "ms"} for name, time in times.items()]}


class BudgetTest(unittest.TestCase):
    limits = {"growth": {"default": 1.5, "still": 0.2}, "benchmarks": {"work/100": {"linux": 10}}}

    def passes(self, times):
        with contextlib.redirect_stdout(io.StringIO()):
            return budget.report(budget.evaluate(self.limits, "linux", budget.medians(document(times))))

    def test_limits_and_missing_results(self):
        self.assertTrue(self.passes({"work/100": 10}))
        self.assertFalse(self.passes({"work/100": 10.1}))
        self.assertFalse(self.passes({"other/100": 1}))

    def test_growth_reveals_a_quadratic_path_below_the_time_limit(self):
        self.assertTrue(self.passes({"work/10": 0.1, "work/100": 1.2}))
        self.assertFalse(self.passes({"work/10": 0.01, "work/100": 1}))
        self.assertTrue(self.passes({"work/100": 1, "still/10": 1, "still/1000": 1.1}))
        self.assertFalse(self.passes({"work/100": 1, "still/10": 1, "still/1000": 10}))

    def test_a_benchmark_without_a_size_has_no_growth(self):
        self.assertTrue(self.passes({"work/100": 1, "whole": 5}))

    def test_failed_benchmark_is_not_a_result(self):
        failed = document({"work/100": 1})
        failed["benchmarks"][0]["error_occurred"] = True
        with self.assertRaises(ValueError):
            budget.medians(failed)

    def test_budget_file_covers_both_platforms(self):
        limits = json.loads((ROOT / "benchmarks" / "budget.json").read_text(encoding="utf-8"))
        source = (ROOT / "benchmarks" / "usage_benchmark.cpp").read_text(encoding="utf-8")
        for name, values in limits["benchmarks"].items():
            self.assertEqual(set(values), {"windows", "linux"})
            self.assertIn(f"BENCHMARK({name.split('/')[0]})", source)


if __name__ == "__main__":
    unittest.main()
