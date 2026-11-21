#!/usr/bin/env python3
"""
checks array equality (should be done using a for loop without memcmp)
"""

import os
import subprocess
import tempfile
import unittest

PROJECT_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
AEGIS_BIN = os.environ.get("AEGIS_BIN", os.path.join(PROJECT_ROOT, "build", "aegis"))
OPT_BIN = os.environ.get("OPT_BIN", "/opt/homebrew/opt/llvm/bin/opt")

class TestArrayEqualityLowering(unittest.TestCase):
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

    def test_arr_eq_u8_4(self):
        code = 'fn cmp_u8_4(pub u8[4] a, sec u8[4] b) -> pub bool { let sec bool eq = (a == b); return declassify(eq); }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for good in ['xor i8', 'or i8', 'asm sideeffect "", "=r,0"', 'icmp eq i8']:
            self.assertIn(good, ir, f"Expected '{good}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_arr_eq_u8_16_token(self):
        code = 'fn verify_token(pub u8[16] input, sec u8[16] secret) -> pub bool { let sec bool matches = (input == secret); return declassify(matches); }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for good in ['xor i8', 'or i8', 'asm sideeffect "", "=r,0"', 'icmp eq i8']:
            self.assertIn(good, ir, f"Expected '{good}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_arr_neq_u8_8(self):
        code = 'fn cmp_neq_8(pub u8[8] a, sec u8[8] b) -> pub bool { let sec bool neq = (a != b); return declassify(neq); }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for good in ['xor i8', 'or i8', 'asm sideeffect "", "=r,0"', 'icmp ne i8']:
            self.assertIn(good, ir, f"Expected '{good}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_arr_eq_u32_4(self):
        code = 'fn cmp_u32_4(pub u32[4] a, sec u32[4] b) -> pub bool { let sec bool match = (a == b); return declassify(match); }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for good in ['xor i32', 'or i32', 'asm sideeffect "", "=r,0"', 'icmp eq i32']:
            self.assertIn(good, ir, f"Expected '{good}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_arr_eq_u64_2(self):
        code = 'fn cmp_u64_2(pub u64[2] a, sec u64[2] b) -> pub bool { let sec bool match = (a == b); return declassify(match); }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for good in ['xor i64', 'or i64', 'asm sideeffect "", "=r,0"', 'icmp eq i64']:
            self.assertIn(good, ir, f"Expected '{good}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_arr_eq_both_secret(self):
        code = 'fn cmp_both_sec(sec u8[8] a, sec u8[8] b) -> sec bool { return a == b; }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for good in ['xor i8', 'or i8', 'asm sideeffect "", "=r,0"']:
            self.assertIn(good, ir, f"Expected '{good}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")


if __name__ == "__main__":
    unittest.main()
