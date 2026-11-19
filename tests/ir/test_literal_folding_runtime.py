"""Checks runtime values of folded constant expressions at -O0 and -O2.
Run: python3 tests/ir/test_literal_folding_runtime.py -v. Override tools with AEGIS_BIN, OPT_BIN or CLANG_BIN.
"""

from __future__ import annotations

import os
import re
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
CLANG = _find_tool("CLANG_BIN", ["clang"]) or ""

MASK = {"u8": 8, "u16": 16, "u32": 32, "u64": 64, "u128": 128}
C_TYPE = {"u8": "uint8_t", "u16": "uint16_t", "u32": "uint32_t", "u64": "uint64_t",
          "u128": "unsigned __int128"}

CONST_CASES = [
    ("u8", "255 + 1 - 1", 255),
    ("u8", "0xFF & 0x0F", 15),
    ("u8", "1 << 7", 128),
    ("u8", "255 >> 4", 15),
    ("u8", "1 << 0", 1),
    ("u8", "7 % 4", 3),
    ("u8", "255 ^ 15", 240),
    ("u8", "200 - 100", 100),
    ("u16", "65535 + 0", 65535),
    ("u16", "1 << 15", 32768),
    ("u16", "256 * 255", 65280),
    ("u32", "4294967295 + 0", 4294967295),
    ("u32", "1 << 31", 2147483648),
    ("u32", "65536 * 65535", 4294901760),
    ("u32", "100 / 3 * 3", 99),
    ("u32", "4294967295 / 2", 2147483647),
    ("u64", "1 << 40", 1 << 40),
    ("u64", "4294967295 + 1", 4294967296),
    ("u64", "4294967296 * 2", 8589934592),
    ("u64", "1 << 63", 1 << 63),
    ("u64", "18446744073709551615 + 0", (1 << 64) - 1),
    ("u64", "(1 << 40) + (1 << 40)", 2 << 40),
    ("u64", "18446744073709551615 / 3", ((1 << 64) - 1) // 3),
    ("u64", "(1 << 40) >> 39", 2),
    ("u64", "(1 << 64) >> 1", 1 << 63),
    ("u128", "1 << 127", 1 << 127),
    ("u128", "(1 << 100) + (1 << 99)", (1 << 100) + (1 << 99)),
    ("u128", "340282366920938463463374607431768211455", (1 << 128) - 1),
    ("u128", "(1 << 64) - 1", (1 << 64) - 1),
    ("u128", "(1 << 127) >> 127", 1),
    ("u128", "1 << 64", 1 << 64),
]

REJECTED = [
    ("u32", "4294967296", "literal 4294967296 does not fit"),
    ("u32", "1 << 40", "literal 1099511627776 does not fit"),
    ("u64", "18446744073709551616", "literal 18446744073709551616 does not fit"),
    ("u128", "1 << 128", "shift amount must be less than 128"),
]

RUNTIME_CASES = [
    ("fn f(pub u64 k) -> pub u64 {\n    return k << 40;\n}\n", "shl i64", 1, 1 << 40),
    ("fn f(pub u64 k) -> pub u64 {\n    return k << 40;\n}\n", "shl i64", 3, 3 << 40),
    ("fn f(pub u64 k) -> pub u64 {\n    return k + (1 << 40);\n}\n", "add i64", 1, (1 << 40) + 1),
    ("fn f(pub u64 k) -> pub u64 {\n    return k + (1 << 40);\n}\n", "add i64", (1 << 64) - 1,
     (1 << 40) - 1),
    ("fn f(pub u32 k) -> pub u32 {\n    return k + 1;\n}\n", "add i32", 4294967295, 0),
]

DRIVER_CONST = """#include <stdint.h>
#include <stdio.h>
{ctype} f(void);
static void pr(unsigned __int128 v) {{
    char b[64]; int n = 0;
    if (!v) {{ puts("0"); return; }}
    while (v) {{ b[n++] = (char)('0' + (int)(v % 10)); v /= 10; }}
    while (n) putchar(b[--n]);
    putchar('\\n');
}}
int main(void) {{ pr((unsigned __int128)f()); return 0; }}
"""

DRIVER_PARAM = """#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
{ctype} f({ctype});
int main(int argc, char **argv) {{
    unsigned long long k = strtoull(argv[1], 0, 10);
    printf("%llu\\n", (unsigned long long)f(({ctype})k));
    return 0;
}}
"""


class LiteralFoldingRuntime(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not os.path.exists(COMPILER):
            raise unittest.SkipTest(f"compiler not found: {COMPILER} (set AEGIS_BIN)")
        if not CLANG:
            raise unittest.SkipTest("clang not found; set CLANG_BIN")
        cls._tmp = tempfile.TemporaryDirectory(prefix="aegis_literal_runtime_")
        cls.dir = cls._tmp.name
        cls.counter = 0

    @classmethod
    def tearDownClass(cls):
        cls._tmp.cleanup()

    def _next(self):
        type(self).counter += 1
        return type(self).counter

    def _compile(self, source):
        n = self._next()
        src = os.path.join(self.dir, f"p{n}.aegis")
        out = os.path.join(self.dir, f"p{n}.ll")
        with open(src, "w", encoding="utf-8") as f:
            f.write(source)
        proc = subprocess.run([COMPILER, src, "--emit-llvm", "-o", out],
                              cwd=self.dir, capture_output=True, text=True, timeout=120)
        return proc, out, n

    def _run(self, ll, n, ctype, driver, arg=None):
        drv = os.path.join(self.dir, f"d{n}.c")
        with open(drv, "w", encoding="utf-8") as f:
            f.write(driver.format(ctype=ctype))
        exe = os.path.join(self.dir, f"e{n}")
        build = subprocess.run([CLANG, "-O0", "-w", "-Wno-override-module", ll, drv, "-o", exe],
                               capture_output=True, text=True, timeout=120)
        if build.returncode != 0:
            raise AssertionError(f"link failed: {build.stderr.strip()}")
        argv = [exe] if arg is None else [exe, str(arg)]
        return subprocess.run(argv, capture_output=True, text=True, timeout=60).stdout.strip()

    def _optimize(self, ll, n):
        out = os.path.join(self.dir, f"p{n}.O2.ll")
        proc = subprocess.run([OPT, "-passes=default<O2>", "-S", ll, "-o", out],
                              capture_output=True, text=True, timeout=120)
        if proc.returncode != 0:
            raise AssertionError(f"opt -O2 failed: {proc.stderr.strip()}")
        return out

    def _const_source(self, ty, expr):
        return f"fn f() -> pub {ty} {{\n    let pub {ty} x = {expr};\n    return x;\n}}\n"

    def test_constant_expressions_have_exact_runtime_values(self):
        arith = re.compile(r"= (add|sub|mul|shl|lshr|udiv|urem|and|or|xor) ")
        for ty, expr, expected in CONST_CASES:
            with self.subTest(type=ty, expr=expr):
                proc, ll, n = self._compile(self._const_source(ty, expr))
                self.assertEqual(proc.returncode, 0, proc.stderr.strip())
                with open(ll, encoding="utf-8") as f:
                    self.assertIsNone(arith.search(f.read()), "folded constant still computed at runtime")
                ctype = C_TYPE[ty]
                self.assertEqual(self._run(ll, n, ctype, DRIVER_CONST), str(expected), "-O0 value")
                opt_ll = self._optimize(ll, n)
                self.assertEqual(self._run(opt_ll, f"{n}o", ctype, DRIVER_CONST), str(expected), "-O2 value")

    def test_out_of_range_constants_are_rejected(self):
        for ty, expr, message in REJECTED:
            with self.subTest(type=ty, expr=expr):
                proc, _, _ = self._compile(self._const_source(ty, expr))
                self.assertEqual(proc.returncode, 1, f"{expr} into {ty} was accepted")
                self.assertRegex(proc.stderr, message)

    def test_runtime_expressions_are_not_folded(self):
        for source, needle, arg, expected in RUNTIME_CASES:
            with self.subTest(arg=arg, needle=needle):
                proc, ll, n = self._compile(source)
                self.assertEqual(proc.returncode, 0, proc.stderr.strip())
                with open(ll, encoding="utf-8") as f:
                    self.assertIn(needle, f.read(), "runtime operation was folded away")
                ty = "u32" if "u32" in source.split("\n")[0] else "u64"
                ctype = C_TYPE[ty]
                driver = DRIVER_PARAM
                self.assertEqual(self._run(ll, n, ctype, driver, arg), str(expected), "-O0 value")
                opt_ll = self._optimize(ll, n)
                self.assertEqual(self._run(opt_ll, f"{n}o", ctype, driver, arg), str(expected), "-O2 value")


if __name__ == "__main__":
    unittest.main(verbosity=2)
