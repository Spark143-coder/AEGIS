#!/usr/bin/env python3
"""
rotl rotr
"""

import os
import subprocess
import tempfile
import unittest

PROJECT_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
AEGIS_BIN = os.environ.get("AEGIS_BIN", os.path.join(PROJECT_ROOT, "build", "aegis"))
OPT_BIN = os.environ.get("OPT_BIN", "/opt/homebrew/opt/llvm/bin/opt")

class TestCircularRotationsLowering(unittest.TestCase):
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

    def test_rotl_u8(self):
        code = 'fn test_rotl8(pub u8 a) -> pub u8 { return rotl(a, 3); }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for good in ['llvm.fshl', 'ret i8']:
            self.assertIn(good, ir, f"Expected '{good}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_rotr_u8(self):
        code = 'fn test_rotr8(pub u8 a) -> pub u8 { return rotr(a, 3); }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for good in ['llvm.fshr', 'ret i8']:
            self.assertIn(good, ir, f"Expected '{good}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_rotl_u16(self):
        code = 'fn test_rotl16(pub u16 a) -> pub u16 { return rotl(a, 5); }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for good in ['llvm.fshl', 'ret i16']:
            self.assertIn(good, ir, f"Expected '{good}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_rotr_u16(self):
        code = 'fn test_rotr16(pub u16 a) -> pub u16 { return rotr(a, 5); }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for good in ['llvm.fshr', 'ret i16']:
            self.assertIn(good, ir, f"Expected '{good}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_rotl_u32(self):
        code = 'fn test_rotl32(pub u32 a) -> pub u32 { return rotl(a, 16); }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for good in ['llvm.fshl', 'ret i32']:
            self.assertIn(good, ir, f"Expected '{good}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_rotr_u32(self):
        code = 'fn test_rotr32(pub u32 a) -> pub u32 { return rotr(a, 7); }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for good in ['llvm.fshr', 'ret i32']:
            self.assertIn(good, ir, f"Expected '{good}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_rotl_u64(self):
        code = 'fn test_rotl64(pub u64 a) -> pub u64 { return rotl(a, 25); }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for good in ['llvm.fshl', 'ret i64']:
            self.assertIn(good, ir, f"Expected '{good}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_rotr_u64(self):
        code = 'fn test_rotr64(pub u64 a) -> pub u64 { return rotr(a, 19); }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for good in ['llvm.fshr', 'ret i64']:
            self.assertIn(good, ir, f"Expected '{good}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_rotation_chacha_quarter(self):
        code = 'fn chacha_round(sec u32 a, sec u32 b, sec u32 c, sec u32 d) -> sec u32 { let sec u32 a1 = a + b; let sec u32 d1 = rotl(d ^ a1, 16); let sec u32 c1 = c + d1; let sec u32 b1 = rotl(b ^ c1, 12); return a1 + b1 + c1 + d1; }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for good in ['llvm.fshl', 'add i32', 'xor i32', 'ret i32']:
            self.assertIn(good, ir, f"Expected '{good}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")


if __name__ == "__main__":
    unittest.main()
