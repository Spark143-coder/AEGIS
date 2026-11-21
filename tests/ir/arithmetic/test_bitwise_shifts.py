#!/usr/bin/env python3

import os
import subprocess
import tempfile
import unittest

PROJECT_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
AEGIS_BIN = os.environ.get("AEGIS_BIN", os.path.join(PROJECT_ROOT, "build", "aegis"))
OPT_BIN = os.environ.get("OPT_BIN", "/opt/homebrew/opt/llvm/bin/opt")

class TestBitwiseShiftsLowering(unittest.TestCase):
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

    def test_and_or_xor_u32(self):
        code = 'fn bitwise_ops(pub u32 a, pub u32 b) -> pub u32 { return (a & b) | (a ^ b); }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for needle in ['and i32', 'or i32', 'xor i32', 'ret i32']:
            self.assertIn(needle, ir, f"Expected '{needle}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_not_operator_u32(self):
        code = 'fn bitwise_not(pub u32 a) -> pub u32 { return ~a; }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for needle in ['xor i32 %t1, -1', 'ret i32']:
            self.assertIn(needle, ir, f"Expected '{needle}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_shl_u32(self):
        code = 'fn shift_left(pub u32 a) -> pub u32 { return a << 4; }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for needle in ['shl i32', 'ret i32']:
            self.assertIn(needle, ir, f"Expected '{needle}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_shr_u32(self):
        code = 'fn shift_right(pub u32 a) -> pub u32 { return a >> 2; }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for needle in ['lshr i32', 'ret i32']:
            self.assertIn(needle, ir, f"Expected '{needle}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_bitwise_u64(self):
        code = 'fn bitwise_64(pub u64 a, pub u64 b) -> pub u64 { return (a & b) ^ (~a); }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for needle in ['and i64', 'xor i64', 'ret i64']:
            self.assertIn(needle, ir, f"Expected '{needle}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_shifts_u8(self):
        code = 'fn shifts_8(pub u8 a) -> pub u8 { return (a << 1) | (a >> 1); }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for needle in ['shl i8', 'lshr i8', 'or i8', 'ret i8']:
            self.assertIn(needle, ir, f"Expected '{needle}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")


if __name__ == "__main__":
    unittest.main()
