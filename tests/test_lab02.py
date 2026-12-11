# SPDX-FileCopyrightText: 2026 BOYZ0221
# SPDX-License-Identifier: Apache-2.0

from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

EXE = Path(sys.argv.pop(1))
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
from evidence import validate_run


class Lab02Test(unittest.TestCase):
    def test_out_of_range_memory_iterations(self):
        self.assertEqual(subprocess.run([EXE, "benchmark", "memory", "--out", "unused",
                                         "--iterations", "1"], timeout=10).returncode, 2)

    def test_missing_output(self):
        self.assertEqual(subprocess.run([EXE, "benchmark", "pipeline"], timeout=10).returncode, 2)

    def test_unavailable_adapter(self):
        with tempfile.TemporaryDirectory() as temp:
            run = Path(temp) / "run"
            command = [EXE, "benchmark", "pipeline", "--out", run, "--adapter", "31"]
            completed = subprocess.run(command, timeout=10)
            self.assertEqual(completed.returncode, 77)
            metadata, rows = validate_run(run)
            self.assertEqual(metadata["validation_result"], "SKIP")
            self.assertEqual(rows, 0)

    def test_existing_output(self):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "sentinel"
            path.write_text("keep", encoding="utf-8")
            self.assertEqual(subprocess.run([EXE, "benchmark", "pipeline", "--out", temp],
                                            timeout=10).returncode, 1)
            self.assertEqual(path.read_text(encoding="utf-8"), "keep")


if __name__ == "__main__":
    unittest.main()
