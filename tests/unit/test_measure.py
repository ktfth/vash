import os
import unittest
from unittest.mock import patch

from bench.measure import benchmark_cpus, benchmark_server


class AffinityTests(unittest.TestCase):
    def test_sibling_threads_share_a_core(self):
        with patch("bench.measure.Path.exists", return_value=True), patch(
            "bench.measure.Path.read_text", side_effect=["0,1", "0,1", "2,3", "2,3", "4,5"]
        ):
            self.assertEqual(benchmark_cpus({0, 1, 2, 3, 4}), [2, 4])

    @unittest.skipUnless(hasattr(os, "sched_getaffinity"), "Linux")
    def test_restore_affinity_on_failure(self):
        original = os.sched_getaffinity(0)
        with patch("bench.measure.Server"), patch("bench.measure.os.sched_setaffinity") as affinity:
            with self.assertRaisesRegex(RuntimeError, "load"):
                with benchmark_server(None, None, None, [2, 4]):
                    raise RuntimeError("load")
            self.assertEqual([call.args[1] for call in affinity.call_args_list], [{2}, {4}, original])
