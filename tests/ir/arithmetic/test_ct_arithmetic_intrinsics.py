#!/usr/bin/env python3
"""
ct_shit
"""

import os
import subprocess
import tempfile
import unittest

PROJECT_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
AEGIS_BIN = os.environ.get("AEGIS_BIN", os.path.join(PROJECT_ROOT, "build", "aegis"))
OPT_BIN = os.environ.get("OPT_BIN", "/opt/homebrew/opt/llvm/bin/opt")

class TestCTArithmeticIntrinsicsLowering(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not os.path.isfile(AEGIS_BIN) or not os.access(AEGIS_BIN, os.X_OK):
            raise unittest.SkipTest(f"AEGIS binary not found: {AEGIS_BIN}")

    def _compile_to_llvm(self, aegis_code: str, extra_args: list = None) -> str:
        with tempfile.NamedTemporaryFile(suffix=".aegis", mode="w", delete=False) as f_in, \
             tempfile.NamedTemporaryFile(suffix=".ll", mode="w", delete=False) as f_out:
            f_in.write(aegis_code.strip() + "\n")
            src_path = f_in.name
            out_path = f_out.name

        try:
            cmd = [AEGIS_BIN, src_path, "-o", out_path]
            if extra_args:
                cmd.extend(extra_args)
            proc = subprocess.run(cmd, capture_output=True, text=True)
            self.assertEqual(proc.returncode, 0, f"Compilation failed: {proc.stderr}")
            with open(out_path, "r") as f:
                ll_content = f.read()
            return ll_content
        finally:
            if os.path.exists(src_path):
                os.remove(src_path)
            if os.path.exists(out_path):
                os.remove(out_path)

    def _verify_with_opt(self, ll_text: str):
        if not os.path.isfile(OPT_BIN):
            return
        with tempfile.NamedTemporaryFile(suffix=".ll", mode="w", delete=False) as f:
            f.write(ll_text)
            ll_path = f.name
        try:
            res = subprocess.run([OPT_BIN, "-passes=verify", "-disable-output", ll_path], capture_output=True, text=True)
            self.assertEqual(res.returncode, 0, f"opt verify failed: {res.stderr}")
        finally:
            if os.path.exists(ll_path):
                os.remove(ll_path)

    def test_ct_mul_u32(self):
        code = 'fn test_ct_mul_32(sec u32 a, sec u32 b) -> sec u32 { return ct_mul(a, b); }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for good in ['aegis.ct_mul.i32', 'ret i32']:
            self.assertIn(good, ir, f"Expected '{good}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_ct_div_u32(self):
        code = 'fn test_ct_div_32(sec u32 a, sec u32 b) -> sec u32 { return ct_div(a, b); }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for good in ['aegis.ct_div.i32', 'ret i32']:
            self.assertIn(good, ir, f"Expected '{good}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_ct_rem_u32(self):
        code = 'fn test_ct_rem_32(sec u32 a, sec u32 b) -> sec u32 { return ct_rem(a, b); }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for good in ['aegis.ct_rem.i32', 'ret i32']:
            self.assertIn(good, ir, f"Expected '{good}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_ct_div_zero_constant_time(self):
        code = 'fn test_div_by_zero(sec u32 a) -> sec u32 { return ct_div(a, 0); }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for good in ['aegis.ct_div.i32', 'ret i32']:
            self.assertIn(good, ir, f"Expected '{good}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_ct_rem_zero_constant_time(self):
        code = 'fn test_rem_by_zero(sec u32 a) -> sec u32 { return ct_rem(a, 0); }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for good in ['aegis.ct_rem.i32', 'ret i32']:
            self.assertIn(good, ir, f"Expected '{good}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_ct_mul_sec_u64(self):
        code = 'fn test_ct_mul_64(sec u64 a, sec u64 b) -> sec u64 { return ct_mul(a, b); }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for good in ['aegis.ct_mul.i64', 'ret i64']:
            self.assertIn(good, ir, f"Expected '{good}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_ct_div_sec_u64(self):
        code = 'fn test_ct_div_64(sec u64 a, sec u64 b) -> sec u64 { return ct_div(a, b); }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for good in ['aegis.ct_div.i64', 'ret i64']:
            self.assertIn(good, ir, f"Expected '{good}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")


if __name__ == "__main__":
    unittest.main()
