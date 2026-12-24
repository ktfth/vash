import copy
import unittest

from bench.ratchet import compare, validate_candidate, verify_update


class RatchetTests(unittest.TestCase):
    def setUp(self):
        metrics = dict.fromkeys(("rps", "p50_us", "p95_us", "p99_us", "rss_kib"), 100)
        self.sample = {"workload": "loopback-v1", "profile": "test", "machine": {"cpus": 2},
                       "metrics": {"h1": metrics.copy(), "h2": metrics.copy()}}
        self.saved = {"workload": "loopback-v1",
                      "profiles": {"test": copy.deepcopy(self.sample)}}

    def test_exact_tolerance_passes_and_each_metric_blocks_independently(self):
        self.sample["metrics"]["h1"]["rps"] = 95
        self.sample["metrics"]["h2"]["p99_us"] = 105
        self.assertTrue(compare(self.saved, self.sample)["passed"])
        self.sample["metrics"]["h2"]["p99_us"] += .001
        result = compare(self.saved, self.sample)
        self.assertFalse(result["passed"])
        self.assertEqual([row["metric"] for row in result["regressions"]], ["h2.p99_us"])

    def test_unrecognized_hardware_and_profile_block(self):
        self.sample["machine"]["cpus"] = 4
        self.assertFalse(compare(self.saved, self.sample)["passed"])
        self.sample["profile"] = "new"
        self.assertFalse(compare(self.saved, self.sample)["passed"])

    def test_committed_baseline_may_improve_only(self):
        updated = copy.deepcopy(self.saved)
        updated["profiles"]["test"]["metrics"]["h1"]["rps"] += 1
        verify_update(self.saved, updated)
        updated["profiles"]["test"]["metrics"]["h2"]["rss_kib"] += 1
        with self.assertRaises(RuntimeError):
            verify_update(self.saved, updated)

    def test_bootstrap_rejects_partial_score_and_invalid_measurement(self):
        gates = {"performance": {"measurement": self.sample, "passed": False}}
        with self.assertRaises(RuntimeError):
            validate_candidate(self.saved, gates)
        for gate in ("build", "correctness", "security", "conformance", "memory",
                     "observability", "deploy", "fuzzing"):
            gates[gate] = {"passed": True}
        self.saved["profiles"].clear()
        validate_candidate(self.saved, gates)
        self.sample["metrics"]["h1"]["p99_us"] = float("nan")
        with self.assertRaises(RuntimeError):
            validate_candidate(self.saved, gates)
