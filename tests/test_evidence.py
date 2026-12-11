# SPDX-FileCopyrightText: 2026 BOYZ0221
# SPDX-License-Identifier: Apache-2.0

import json
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
from evidence import validate_run
from experiment import compare_presentmon


class EvidenceTest(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.run = Path(directory.name)
        (self.run / "raw").mkdir()
        self.metadata = {
            "experiment_id": "TEST-01", "experiment_version": "0.1", "schema_version": 1,
            "git_commit": "0" * 40, "module": "memory", "evidence_kind": "synthetic_test",
            "gpu_model": "none", "gpu_device_id": "none", "driver_version": "none",
            "os_version": "test", "compiler_version": "test", "configuration": {},
            "input_size": 8, "input_unit": "bytes", "seed": 1, "timing_unit": "us",
            "validation_result": "PASS", "sample_count": 1, "limitations": ["test only"],
            "status_reason": "",
        }
        self.write_metadata()
        self.samples = self.run / "raw" / "samples.csv"
        self.samples.write_text("sample_id,metric,value,unit,clock\n1,write,2,us,cpu_qpc\n",
                                encoding="utf-8")

    def write_metadata(self):
        (self.run / "run.json").write_text(json.dumps(self.metadata), encoding="utf-8")

    def test_accepts_valid_run(self):
        self.assertEqual(validate_run(self.run)[1], 1)

    def test_rejects_wrong_count(self):
        self.metadata["sample_count"] = 2
        self.write_metadata()
        with self.assertRaisesRegex(ValueError, "sample count mismatch"):
            validate_run(self.run)

    def test_rejects_zero_commit_for_measurement(self):
        self.metadata["evidence_kind"] = "measured"
        self.write_metadata()
        with self.assertRaisesRegex(ValueError, "zero git_commit"):
            validate_run(self.run)

    def test_rejects_nonfinite_sample(self):
        self.samples.write_text("sample_id,metric,value,unit,clock\n1,write,NaN,us,cpu_qpc\n",
                                encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "invalid sample"):
            validate_run(self.run)

    def test_accepts_skip_without_samples(self):
        self.metadata.update(validation_result="SKIP", sample_count=0, status_reason="unsupported")
        self.write_metadata()
        self.samples.write_text("sample_id,metric,value,unit,clock\n", encoding="utf-8")
        self.assertEqual(validate_run(self.run)[1], 0)

    def test_presentmon_comparison_reports_rows_not_frames(self):
        self.metadata["module"] = "etw"
        self.metadata["configuration"] = {"present_process_id": "42", "present_calls_recorded": "2",
                                          "etw_pairs_matched": "2"}
        self.write_metadata()
        derived = self.run / "presentmon.csv"
        derived.write_text("ProcessID,PresentMode\n42,synthetic\n43,synthetic\n", encoding="utf-8")
        result = compare_presentmon(self.run, derived, "fixture-v1")
        self.assertEqual(result["application_calls"], 2)
        self.assertEqual(result["presentmon_rows_for_pid"], 1)
        self.assertIsNone(result["displayed_frames"])


if __name__ == "__main__":
    unittest.main()
