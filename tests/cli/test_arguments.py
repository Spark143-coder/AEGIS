"""Checks that malformed command lines are rejected with a usage error.
Run: python3 tests/cli/test_arguments.py -v. Override the compiler with AEGIS_BIN.
"""

from __future__ import annotations

import os
import subprocess
import tempfile
import unittest

REPO_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
COMPILER = os.environ.get("AEGIS_BIN", os.path.join(REPO_ROOT, "build-qa-rel", "aegis"))

GOOD = "fn f() -> pub u8 {\n    return 0;\n}\n"


class Arguments(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not os.path.exists(COMPILER):
            raise unittest.SkipTest(f"compiler not found: {COMPILER} (set AEGIS_BIN)")
        cls._tmp = tempfile.TemporaryDirectory(prefix="aegis_arguments_")
        cls.dir = cls._tmp.name
        cls.src = os.path.join(cls.dir, "good.aegis")
        with open(cls.src, "w", encoding="utf-8") as f:
            f.write(GOOD)

    @classmethod
    def tearDownClass(cls):
        cls._tmp.cleanup()

    def _run(self, *args, stdin=None):
        return subprocess.run([COMPILER, *args], cwd=self.dir, input=stdin,
                              capture_output=True, text=True, timeout=120)

    def assertUsageError(self, proc, message):
        self.assertEqual(proc.returncode, 1, f"exited {proc.returncode}, expected usage error")
        self.assertIn(message, proc.stderr)
        self.assertIn("Usage: aegis", proc.stderr)

    def test_dangling_output_option_is_rejected(self):
        self.assertUsageError(self._run(self.src, "-o"), "option -o requires a file name")

    def test_output_option_followed_by_option_is_rejected(self):
        self.assertUsageError(self._run(self.src, "-o", "--emit-llvm"),
                              "option -o requires a file name")

    def test_empty_output_name_is_rejected(self):
        self.assertUsageError(self._run(self.src, "-o", ""), "option -o requires a file name")

    def test_unknown_option_before_input_is_rejected(self):
        proc = self._run("--bogus", self.src)
        self.assertUsageError(proc, "unknown option: --bogus")
        self.assertNotIn("Could not open input file", proc.stderr)

    def test_unknown_option_after_input_is_rejected(self):
        self.assertUsageError(self._run(self.src, "--bogus"), "unknown option: --bogus")

    def test_extra_input_is_rejected(self):
        self.assertUsageError(self._run(self.src, "other.aegis"),
                              "unexpected extra argument: other.aegis")

    def test_empty_argument_is_rejected(self):
        self.assertUsageError(self._run("", self.src), "empty argument")

    def test_repeated_output_option_is_rejected(self):
        out_a = os.path.join(self.dir, "a.ll")
        out_b = os.path.join(self.dir, "b.ll")
        proc = self._run(self.src, "-o", out_a, "-o", out_b, "--emit-llvm")
        self.assertUsageError(proc, "option -o given more than once")
        self.assertFalse(os.path.exists(out_a))
        self.assertFalse(os.path.exists(out_b))

    def test_valid_invocation_succeeds_in_either_order(self):
        out = os.path.join(self.dir, "ok.ll")
        proc = self._run("--emit-llvm", "-o", out, self.src)
        self.assertEqual(proc.returncode, 0, proc.stderr.strip())
        with open(out, encoding="utf-8") as f:
            self.assertIn("define i8 @f(", f.read())
        proc = self._run(self.src, "-o", out, "--emit-llvm")
        self.assertEqual(proc.returncode, 0, proc.stderr.strip())

    def test_program_from_stdin_succeeds(self):
        proc = self._run(stdin=GOOD)
        self.assertEqual(proc.returncode, 0, proc.stderr.strip())
        self.assertIn("Semantic analysis passed.", proc.stdout)


if __name__ == "__main__":
    unittest.main(verbosity=2)
