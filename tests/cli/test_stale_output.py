"""Checks that a failed compile removes a stale -o output file.
Run: python3 tests/cli/test_stale_output.py -v. Override the compiler with AEGIS_BIN.
"""

from __future__ import annotations

import os
import subprocess
import tempfile
import unittest

REPO_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
COMPILER = os.environ.get("AEGIS_BIN", os.path.join(REPO_ROOT, "build-qa-rel", "aegis"))

GOOD = "fn f() -> pub u8 {\n    return 0;\n}\n"
SEMANTIC_BAD = "fn f() -> pub u8 {\n    return zz;\n}\n"
PARSE_BAD = "fn f( -> pub u8 {\n}\n"
STALE = "OLD CONTENT\n"


class StaleOutput(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not os.path.exists(COMPILER):
            raise unittest.SkipTest(f"compiler not found: {COMPILER} (set AEGIS_BIN)")
        cls._tmp = tempfile.TemporaryDirectory(prefix="aegis_stale_output_")
        cls.dir = cls._tmp.name

    @classmethod
    def tearDownClass(cls):
        cls._tmp.cleanup()

    def _write(self, name, text):
        path = os.path.join(self.dir, name)
        with open(path, "w", encoding="utf-8") as f:
            f.write(text)
        return path

    def _run(self, *args):
        return subprocess.run([COMPILER, *args], cwd=self.dir,
                              capture_output=True, text=True, timeout=120)

    def test_semantic_failure_removes_stale_output(self):
        src = self._write("semantic_bad.aegis", SEMANTIC_BAD)
        out = self._write("out_semantic.ll", STALE)
        proc = self._run(src, "--emit-llvm", "-o", out)
        self.assertEqual(proc.returncode, 1)
        self.assertFalse(os.path.exists(out), "stale output survived a failed compile")

    def test_parse_failure_removes_stale_output(self):
        src = self._write("parse_bad.aegis", PARSE_BAD)
        out = self._write("out_parse.ll", STALE)
        proc = self._run(src, "--emit-llvm", "-o", out)
        self.assertEqual(proc.returncode, 1)
        self.assertFalse(os.path.exists(out), "stale output survived a failed compile")

    def test_missing_input_removes_stale_output(self):
        out = self._write("out_missing.ll", STALE)
        proc = self._run(os.path.join(self.dir, "no_such_input.aegis"), "--emit-llvm", "-o", out)
        self.assertEqual(proc.returncode, 1)
        self.assertFalse(os.path.exists(out), "stale output survived a failed compile")

    def test_successful_compile_writes_output(self):
        src = self._write("good.aegis", GOOD)
        out = self._write("out_good.ll", STALE)
        proc = self._run(src, "--emit-llvm", "-o", out)
        self.assertEqual(proc.returncode, 0, proc.stderr.strip())
        with open(out, encoding="utf-8") as f:
            self.assertIn("define i8 @f(", f.read())

    def test_input_named_by_output_is_kept(self):
        src = self._write("same_bad.aegis", SEMANTIC_BAD)
        proc = self._run(src, "--emit-llvm", "-o", src)
        self.assertEqual(proc.returncode, 1)
        with open(src, encoding="utf-8") as f:
            self.assertEqual(f.read(), SEMANTIC_BAD)

    def test_directory_named_by_output_is_kept(self):
        src = self._write("dir_bad.aegis", SEMANTIC_BAD)
        out = os.path.join(self.dir, "out_dir")
        os.makedirs(out, exist_ok=True)
        proc = self._run(src, "--emit-llvm", "-o", out)
        self.assertEqual(proc.returncode, 1)
        self.assertTrue(os.path.isdir(out), "directory named by -o was removed")

    def test_device_named_by_output_is_kept(self):
        if not os.path.exists("/dev/null"):
            self.skipTest("/dev/null not available")
        src = self._write("dev_bad.aegis", SEMANTIC_BAD)
        proc = self._run(src, "--emit-llvm", "-o", "/dev/null")
        self.assertEqual(proc.returncode, 1)
        self.assertTrue(os.path.exists("/dev/null"))


if __name__ == "__main__":
    unittest.main(verbosity=2)
