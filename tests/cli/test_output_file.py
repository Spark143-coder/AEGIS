"""Checks that a failed -o output write makes the compiler exit nonzero.
Run: python3 tests/cli/test_output_file.py -v. Override the compiler with AEGIS_BIN.
"""

from __future__ import annotations

import os
import shutil
import subprocess
import tempfile
import unittest

REPO_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
COMPILER = os.environ.get("AEGIS_BIN", os.path.join(REPO_ROOT, "build-qa-rel", "aegis"))

PROGRAM = "fn f() -> pub u8 {\n    return 0;\n}\n"


class OutputFile(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not os.path.exists(COMPILER):
            raise unittest.SkipTest(f"compiler not found: {COMPILER} (set AEGIS_BIN)")
        cls._tmp = tempfile.TemporaryDirectory(prefix="aegis_output_file_")
        cls.dir = cls._tmp.name
        cls.src = os.path.join(cls.dir, "prog.aegis")
        with open(cls.src, "w", encoding="utf-8") as f:
            f.write(PROGRAM)

    @classmethod
    def tearDownClass(cls):
        cls._tmp.cleanup()

    def _run(self, output):
        return subprocess.run([COMPILER, self.src, "--emit-llvm", "-o", output],
                              cwd=self.dir, capture_output=True, text=True, timeout=120)

    def test_writable_output_succeeds(self):
        out = os.path.join(self.dir, "good.ll")
        proc = self._run(out)
        self.assertEqual(proc.returncode, 0, proc.stderr.strip())
        with open(out, encoding="utf-8") as f:
            self.assertIn("define i8 @f(", f.read())

    def test_missing_directory_fails(self):
        out = os.path.join(self.dir, "no_such_dir", "out.ll")
        proc = self._run(out)
        self.assertEqual(proc.returncode, 1, "unwritable -o path exited with success")
        self.assertIn("Could not open output file", proc.stderr)
        self.assertFalse(os.path.exists(out))

    def test_directory_as_output_fails(self):
        proc = self._run(self.dir)
        self.assertEqual(proc.returncode, 1, "directory used as -o path exited with success")
        self.assertIn("Could not open output file", proc.stderr)

    def test_failed_write_fails(self):
        if not os.path.exists("/dev/full"):
            self.skipTest("/dev/full not available")
        proc = self._run("/dev/full")
        self.assertEqual(proc.returncode, 1, "failed write exited with success")
        self.assertIn("Could not write output file", proc.stderr)

    def test_no_output_option_succeeds(self):
        proc = subprocess.run([COMPILER, self.src], cwd=self.dir,
                              capture_output=True, text=True, timeout=120)
        self.assertEqual(proc.returncode, 0, proc.stderr.strip())


if __name__ == "__main__":
    unittest.main(verbosity=2)
