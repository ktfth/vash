import json
import tempfile
import unittest
from pathlib import Path

from bench.interference_report import compare
from tools.check_http105 import check


class EvidenceTests(unittest.TestCase):
    def test_requires_contiguous_unique_sources(self):
        row = "| R001 | [title](https://example.org/paper) | io | why | abstract | test |"
        self.assertEqual(check(row, 1), 1)
        for invalid in (row + "\n" + row, row.replace("001", "002"),
                        row.replace("https://example.org/paper", "")):
            with self.assertRaises(ValueError):
                check(invalid, 1)

    def test_incomplete_download_excludes_pair(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            for i in range(5):
                for key in ("A0", "A1", "B0", "B1"):
                    sample = dict(stable=True, latency_us=[10, 25, 200 if key == "A1" else 100],
                                  n=10, valid_rps=100, slow={"status": "ok"})
                    path = folder / f"same-{i}-{key[0]}-{key[1]}.json"
                    path.write_text(json.dumps(sample))
            valid = compare(folder, "same")
            self.assertTrue(valid["passed"])
            self.assertEqual(valid["valid_stats"]["A"]["median"], 2)
            sample["slow"]["status"] = "incomplete"
            path.write_text(json.dumps(sample))
            invalid = compare(folder, "same")
            self.assertFalse(invalid["passed"])
            self.assertEqual(invalid["valid_stats"]["B"]["n"], 4)
