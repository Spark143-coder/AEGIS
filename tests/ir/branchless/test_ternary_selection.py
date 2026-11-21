#!/usr/bin/env python3
"""
checks const time guarantee for ternary operators

procedure for (x = cond ? a : b):
    1-bit bool t = cond
    mask = 0 - cast_i32(t)  // mask = 0xFF.. if a < b, 0x000 if a >= b
    x = b ^ ((b ^ a) & mask)

should not involve branches at all
"""

import os
import subprocess
import tempfile
import unittest

PROJECT_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
AEGIS_BIN = os.environ.get("AEGIS_BIN", os.path.join(PROJECT_ROOT, "build", "aegis"))
OPT_BIN = os.environ.get("OPT_BIN", "/opt/homebrew/opt/llvm/bin/opt")

class TestBranchlessTernarySelection(unittest.TestCase):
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

    def test_ternary_u8(self):
        code = 'fn select_u8(sec bool c, sec u8 a, sec u8 b) -> sec u8 { return c ? a : b; }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for good in ['call i8 asm sideeffect "", "=r,0"', 'sub i8 0', 'and i8', 'xor i8']:
            self.assertIn(good, ir, f"Expected '{good}' in LLVM IR")
        for bad in ['br i1']:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_ternary_u16(self):
        code = 'fn select_u16(sec bool c, sec u16 a, sec u16 b) -> sec u16 { return c ? a : b; }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for good in ['call i16 asm sideeffect "", "=r,0"', 'sub i16 0', 'and i16', 'xor i16']:
            self.assertIn(good, ir, f"Expected '{good}' in LLVM IR")
        for bad in ['br i1']:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_ternary_u32(self):
        code = 'fn select_u32(sec bool c, sec u32 a, sec u32 b) -> sec u32 { return c ? a : b; }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for good in ['call i32 asm sideeffect "", "=r,0"', 'sub i32 0', 'and i32', 'xor i32']:
            self.assertIn(good, ir, f"Expected '{good}' in LLVM IR")
        for bad in ['br i1']:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_ternary_u64(self):
        code = 'fn select_u64(sec bool c, sec u64 a, sec u64 b) -> sec u64 { return c ? a : b; }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for good in ['call i64 asm sideeffect "", "=r,0"', 'sub i64 0', 'and i64', 'xor i64']:
            self.assertIn(good, ir, f"Expected '{good}' in LLVM IR")
        for bad in ['br i1']:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_ternary_u128(self):
        code = 'fn select_u128(sec bool c, sec u128 a, sec u128 b) -> sec u128 { return c ? a : b; }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for good in ['call i64 asm sideeffect "", "=r,0"', 'sub i128 0', 'and i128', 'xor i128']:
            self.assertIn(good, ir, f"Expected '{good}' in LLVM IR")
        for bad in ['br i1']:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_nested_ternary(self):
        code = 'fn nested_select(sec bool c1, sec bool c2, sec u32 a, sec u32 b, sec u32 c) -> sec u32 { return c1 ? a : (c2 ? b : c); }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for good in ['call i32 asm sideeffect "", "=r,0"']:
            self.assertIn(good, ir, f"Expected '{good}' in LLVM IR")
        for bad in ['br i1']:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_constant_time_min_max(self):
        code = 'fn ct_min_max(sec u32 a, sec u32 b) -> sec u32 { let sec bool lt = (a < b); let sec u32 min_val = lt ? a : b; let sec u32 max_val = lt ? b : a; return min_val + max_val; }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for good in ['call i32 asm sideeffect "", "=r,0"', 'icmp ult i32']:
            self.assertIn(good, ir, f"Expected '{good}' in LLVM IR")
        for bad in ['br i1']:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_conditional_swap_pattern(self):
        code = 'fn ct_swap(sec bool bit, sec u32 x, sec u32 y) -> sec u32 { let sec u32 nx = bit ? y : x; let sec u32 ny = bit ? x : y; return nx ^ ny; }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for good in ['call i32 asm sideeffect "", "=r,0"']:
            self.assertIn(good, ir, f"Expected '{good}' in LLVM IR")
        for bad in ['br i1']:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")


if __name__ == "__main__":
    unittest.main()
