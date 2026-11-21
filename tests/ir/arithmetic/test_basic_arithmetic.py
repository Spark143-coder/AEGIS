#!/usr/bin/env python3

import os
import subprocess
import tempfile
import unittest

PROJECT_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
AEGIS_BIN = os.environ.get("AEGIS_BIN", os.path.join(PROJECT_ROOT, "build", "aegis"))
OPT_BIN = os.environ.get("OPT_BIN", "/opt/homebrew/opt/llvm/bin/opt")

class TestBasicArithmeticLowering(unittest.TestCase):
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

    def test_add_sub_u32(self):
        code = 'fn op_add_sub(pub u32 a, pub u32 b) -> pub u32 { return (a + b) - 5; }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for needle in ['add i32', 'sub i32', 'ret i32']:
            self.assertIn(needle, ir, f"Expected '{needle}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_mul_u32(self):
        code = 'fn op_mul(pub u32 a, pub u32 b) -> pub u32 { return a * b; }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for needle in ['mul i32', 'ret i32']:
            self.assertIn(needle, ir, f"Expected '{needle}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_udiv_urem_u32(self):
        code = 'fn op_div_rem(pub u32 a, pub u32 b) -> pub u32 { return (a / b) + (a % b); }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for needle in ['udiv i32', 'urem i32', 'ret i32']:
            self.assertIn(needle, ir, f"Expected '{needle}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_arithmetic_u8(self):
        code = 'fn op_u8(pub u8 a, pub u8 b) -> pub u8 { return (a + b) * 2; }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for needle in ['add i8', 'mul i8', 'ret i8']:
            self.assertIn(needle, ir, f"Expected '{needle}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_arithmetic_u16(self):
        code = 'fn op_u16(pub u16 a, pub u16 b) -> pub u16 { return (a - b) / 3; }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for needle in ['sub i16', 'udiv i16', 'ret i16']:
            self.assertIn(needle, ir, f"Expected '{needle}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_arithmetic_u64(self):
        code = 'fn op_u64(pub u64 a, pub u64 b) -> pub u64 { return (a * b) + (a / b); }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for needle in ['mul i64', 'udiv i64', 'ret i64']:
            self.assertIn(needle, ir, f"Expected '{needle}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_arithmetic_u128(self):
        code = 'fn op_u128(pub u128 a, pub u128 b) -> pub u128 { return a + b; }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for needle in ['add i128', 'ret i128']:
            self.assertIn(needle, ir, f"Expected '{needle}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")


if __name__ == "__main__":
    unittest.main()
