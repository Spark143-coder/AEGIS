"""Checks array size limits and backend lowering of large arrays (D3 regression).
Run: python3 tests/ir/test_array_size_bound.py -v. Override tools with AEGIS_BIN, OPT_BIN or LLC_BIN.
"""

from __future__ import annotations

import os
import shutil
import subprocess
import tempfile
import unittest

REPO_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))


def _find_tool(env_var, candidates):
    explicit = os.environ.get(env_var)
    if explicit:
        return explicit
    for name in candidates:
        path = shutil.which(name)
        if path:
            return path
    return None


COMPILER = os.environ.get("AEGIS_BIN", os.path.join(REPO_ROOT, "build-qa-rel", "aegis"))
OPT = _find_tool("OPT_BIN", ["opt-18", "opt"]) or ""
LLC = _find_tool("LLC_BIN", ["llc-18", "llc"]) or ""

MAX_BYTES = (1 << 63) - 1

REJECTED = [
    ("u8", 1 << 63),
    ("u8", (1 << 64) - 1),
    ("u16", 1 << 62),
    ("u128", 1 << 59),
]

ACCEPTED = [
    ("u8", MAX_BYTES),
    ("u16", MAX_BYTES // 2),
    ("u128", MAX_BYTES // 16),
    ("u8", 65536),
    ("u8", 1 << 32),
]


def program(elem, size):
    return (
        f"fn f(pub u32 i) -> pub {elem} {{\n"
        f"    let pub {elem}[{size}] v;\n"
        f"    return v[0];\n"
        f"}}\n"
    )


class ArraySizeBound(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not os.path.exists(COMPILER):
            raise unittest.SkipTest(f"compiler not found: {COMPILER} (set AEGIS_BIN)")
        cls._tmp = tempfile.TemporaryDirectory(prefix="aegis_array_size_")
        cls.dir = cls._tmp.name

    @classmethod
    def tearDownClass(cls):
        cls._tmp.cleanup()

    def _compile(self, name, elem, size):
        src = os.path.join(self.dir, name + ".aegis")
        out = os.path.join(self.dir, name + ".ll")
        with open(src, "w", encoding="utf-8") as f:
            f.write(program(elem, size))
        if os.path.exists(out):
            os.remove(out)
        proc = subprocess.run([COMPILER, src, "--emit-llvm", "-o", out],
                              cwd=self.dir, capture_output=True, text=True, timeout=300)
        return proc, out

    def test_oversized_arrays_are_rejected(self):
        for i, (elem, size) in enumerate(REJECTED):
            with self.subTest(elem=elem, size=size):
                proc, _ = self._compile(f"reject{i}", elem, size)
                self.assertEqual(proc.returncode, 1, "oversized array was accepted")
                self.assertIn("Array size is too large", proc.stderr)

    def test_boundary_arrays_are_accepted_and_verify(self):
        if not OPT:
            self.skipTest("LLVM opt not found; set OPT_BIN")
        for i, (elem, size) in enumerate(ACCEPTED[:3]):
            with self.subTest(elem=elem, size=size):
                proc, out = self._compile(f"boundary{i}", elem, size)
                self.assertEqual(proc.returncode, 0, proc.stderr.strip())
                check = subprocess.run([OPT, "-passes=verify", "-disable-output", out],
                                       capture_output=True, text=True, timeout=300)
                self.assertEqual(check.returncode, 0, check.stderr.strip())

    def test_large_arrays_lower_with_llc(self):
        if not LLC:
            self.skipTest("LLVM llc not found; set LLC_BIN")
        for i, (elem, size) in enumerate(ACCEPTED[3:]):
            with self.subTest(elem=elem, size=size):
                proc, out = self._compile(f"lower{i}", elem, size)
                self.assertEqual(proc.returncode, 0, proc.stderr.strip())
                lower = subprocess.run([LLC, "-O0", out, "-o", os.devnull],
                                       capture_output=True, text=True, timeout=300)
                self.assertEqual(lower.returncode, 0,
                                 f"llc failed with status {lower.returncode}")

    def test_uninitialized_array_uses_memset(self):
        proc, out = self._compile("memset", "u8", 65536)
        self.assertEqual(proc.returncode, 0, proc.stderr.strip())
        with open(out, encoding="utf-8") as f:
            text = f.read()
        self.assertIn("call void @llvm.memset.p0.i64(ptr", text)
        self.assertNotIn("zeroinitializer", text)


if __name__ == "__main__":
    unittest.main(verbosity=2)
