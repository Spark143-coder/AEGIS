"""Checks that zeroization stores survive LLVM -O2 (D1 regression).
Run: python3 tests/ir/test_zeroize_o2.py -v. Override tools with AEGIS_BIN or OPT_BIN.
"""

from __future__ import annotations

import os
import re
import shutil
import subprocess
import tempfile
import unittest

REPO_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))

PROGRAMS = {
    "single_return_arrays_and_scalars": (
        "fn single(sec u32 k) -> pub u32 {\n"
        "    let sec u8[4] buf = [1, 2, 3, 4];\n"
        "    let sec u32 t = k ^ 5;\n"
        "    zeroize(buf);\n"
        "    return declassify(t);\n"
        "}\n",
        False,
    ),
    "single_return_array_parameter": (
        "fn wipe(sec u8[4] a) -> pub u8 {\n"
        "    zeroize(a);\n"
        "    return 0;\n"
        "}\n",
        False,
    ),
    "single_return_scalar_parameter": (
        "fn keyed(sec u32 k) -> pub u8 {\n"
        "    return 0;\n"
        "}\n",
        False,
    ),
    "multi_return_array": (
        "fn multi(sec u8 x) -> pub u8 {\n"
        "    let sec u8[4] buf = [1, 2, 3, 4];\n"
        "    if (declassify(x) == 0) {\n"
        "        zeroize(buf);\n"
        "        return 1;\n"
        "    }\n"
        "    zeroize(buf);\n"
        "    return 0;\n"
        "}\n",
        True,
    ),
}

VOLATILE_ZERO = re.compile(r"store volatile i\d+ 0, ptr")
PLAIN_ZERO = re.compile(r"store i\d+ 0, ptr")
RETURN = re.compile(r"^\s*ret ", re.MULTILINE)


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


def compile_ir(workdir, name, source):
    src = os.path.join(workdir, name + ".aegis")
    out = os.path.join(workdir, name + ".ll")
    with open(src, "w", encoding="utf-8") as f:
        f.write(source)
    proc = subprocess.run([COMPILER, src, "--emit-llvm", "-o", out],
                          cwd=workdir, capture_output=True, text=True, timeout=120)
    if proc.returncode != 0:
        raise AssertionError(f"{name}: compiler exited {proc.returncode}: {proc.stderr.strip()}")
    with open(out, encoding="utf-8") as f:
        return out, f.read()


def run_opt(args, ir_path):
    return subprocess.run([OPT] + args + [ir_path], capture_output=True, text=True, timeout=120)


def optimize_o2(workdir, name, ir_path):
    out = os.path.join(workdir, name + ".O2.ll")
    proc = subprocess.run([OPT, "-passes=default<O2>", "-S", ir_path, "-o", out],
                          capture_output=True, text=True, timeout=120)
    if proc.returncode != 0:
        raise AssertionError(f"{name}: opt -O2 failed: {proc.stderr.strip()}")
    with open(out, encoding="utf-8") as f:
        return f.read()


@unittest.skipUnless(OPT, "LLVM opt (opt-18 or opt) not found; set OPT_BIN")
class ZeroizeSurvivesO2(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not os.path.exists(COMPILER):
            raise unittest.SkipTest(f"compiler not found: {COMPILER} (set AEGIS_BIN)")
        cls._tmp = tempfile.TemporaryDirectory(prefix="aegis_zeroize_o2_")
        cls.workdir = cls._tmp.name
        cls.ir = {}
        for name, (source, _) in PROGRAMS.items():
            path, text = compile_ir(cls.workdir, name, source)
            cls.ir[name] = (path, text, optimize_o2(cls.workdir, name, path))

    @classmethod
    def tearDownClass(cls):
        cls._tmp.cleanup()

    def test_unoptimized_ir_contains_volatile_scrubs(self):
        for name in PROGRAMS:
            _, o0, _ = self.ir[name]
            with self.subTest(program=name):
                self.assertGreater(len(VOLATILE_ZERO.findall(o0)), 0,
                                   "no volatile scrub stores emitted at -O0")

    def test_single_return_scrubs_survive_o2(self):
        for name, (_, multi) in PROGRAMS.items():
            if multi:
                continue
            _, o0, o2 = self.ir[name]
            with self.subTest(program=name):
                n0 = len(VOLATILE_ZERO.findall(o0))
                n2 = len(VOLATILE_ZERO.findall(o2))
                self.assertGreater(n0, 0, "nothing to scrub: test would be vacuous")
                self.assertEqual(n2, n0,
                                 f"-O2 removed scrub stores: {n0} at -O0, {n2} at -O2")

    def test_multi_return_scrubs_survive_o2(self):
        _, o0, o2 = self.ir["multi_return_array"]
        with self.subTest(program="multi_return_array"):
            rets = len(RETURN.findall(o0))
            self.assertEqual(rets, 2, "expected two return paths in the -O0 IR")
            per_path = len(VOLATILE_ZERO.findall(o0)) // rets
            self.assertGreater(per_path, 0, "nothing to scrub: test would be vacuous")
            n2 = len(VOLATILE_ZERO.findall(o2))
            self.assertGreaterEqual(n2, per_path,
                                    f"-O2 kept {n2} scrub stores; one return path needs {per_path}")

    def test_no_plain_zero_store_survives_o2(self):
        for name in PROGRAMS:
            _, _, o2 = self.ir[name]
            with self.subTest(program=name):
                self.assertEqual(len(PLAIN_ZERO.findall(o2)), 0,
                                 "a non-volatile zero store survived -O2 (scrub can be deleted)")

    def test_ir_verifies_before_and_after_o2(self):
        for name in PROGRAMS:
            path, _, _ = self.ir[name]
            with self.subTest(program=name, stage="O0"):
                proc = run_opt(["-passes=verify", "-disable-output"], path)
                self.assertEqual(proc.returncode, 0, proc.stderr.strip())
            o2_path = os.path.join(self.workdir, name + ".O2.ll")
            with self.subTest(program=name, stage="O2"):
                proc = run_opt(["-passes=verify", "-disable-output"], o2_path)
                self.assertEqual(proc.returncode, 0, proc.stderr.strip())


if __name__ == "__main__":
    unittest.main(verbosity=2)
