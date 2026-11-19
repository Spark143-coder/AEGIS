"""Checks diagnostics for constant folding failures.
Run: python3 tests/folding/test_literal_folding.py -v. Override the compiler with AEGIS_BIN.
"""

from __future__ import annotations

import os
import subprocess
import tempfile
import unittest

REPO_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
COMPILER = os.environ.get("AEGIS_BIN", os.path.join(REPO_ROOT, "build-qa-rel", "aegis"))

MAX_U128 = "340282366920938463463374607431768211455"


def program(target, expr):
    return f"fn f() -> pub {target} {{\n    let pub {target} x = {expr};\n    return x;\n}}\n"


class LiteralFolding(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not os.path.exists(COMPILER):
            raise unittest.SkipTest(f"compiler not found: {COMPILER} (set AEGIS_BIN)")
        cls._tmp = tempfile.TemporaryDirectory(prefix="aegis_folding_")
        cls.dir = cls._tmp.name

    @classmethod
    def tearDownClass(cls):
        cls._tmp.cleanup()

    def _compile(self, target, expr):
        src = os.path.join(self.dir, "t.aegis")
        with open(src, "w", encoding="utf-8") as f:
            f.write(program(target, expr))
        return subprocess.run([COMPILER, src, "--emit-llvm", "-o", os.path.join(self.dir, "t.ll")],
                              cwd=self.dir, capture_output=True, text=True, timeout=120)

    def assertRejectedWith(self, target, expr, message):
        proc = self._compile(target, expr)
        self.assertEqual(proc.returncode, 1, f"{expr} into {target} was accepted")
        self.assertIn(message, proc.stderr)
        self.assertNotIn("type mismatch", proc.stderr)

    def test_negative_constant_is_reported_for_every_target(self):
        for target in ["u8", "u32", "u128"]:
            with self.subTest(target=target):
                self.assertRejectedWith(target, "0 - 1", "constant expression is negative (0 - 1 is below zero)")

    def test_oversized_shift_is_reported(self):
        for expr in ["1 << 128", "1 << 200"]:
            with self.subTest(expr=expr):
                self.assertRejectedWith("u128", expr, "shift amount must be less than 128")

    def test_constant_overflow_is_reported(self):
        self.assertRejectedWith("u128", f"{MAX_U128} + 1", "constant expression does not fit in 128 bits")
        self.assertRejectedWith("u128", f"{MAX_U128} * 2", "constant expression does not fit in 128 bits")

    def test_division_by_zero_is_reported(self):
        self.assertRejectedWith("u8", "1 / 0", "division by zero in constant expression")

    def test_literal_that_does_not_fit_target_is_reported(self):
        self.assertRejectedWith("u8", "200 + 100", "literal 300 does not fit in pub u8")

    def test_valid_constant_expressions_compile(self):
        for target, expr in [("u8", "1 + 2"), ("u8", "255 - 255"), ("u8", "5 >> 200"),
                             ("u128", "1 << 127"), ("u8", "(1 + 2) * 3")]:
            with self.subTest(expr=expr, target=target):
                proc = self._compile(target, expr)
                self.assertEqual(proc.returncode, 0, proc.stderr.strip())

    def test_constant_comparison_compiles(self):
        src = os.path.join(self.dir, "cmp.aegis")
        with open(src, "w", encoding="utf-8") as f:
            f.write("fn f() -> pub bool {\n    let pub bool b = 1 < 2;\n    return b;\n}\n")
        proc = subprocess.run([COMPILER, src], cwd=self.dir, capture_output=True, text=True, timeout=120)
        self.assertEqual(proc.returncode, 0, proc.stderr.strip())


if __name__ == "__main__":
    unittest.main(verbosity=2)
