#!/usr/bin/env python3
"""
scan whole array while indexing with sec
"""

import os
import subprocess
import tempfile
import unittest

PROJECT_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
AEGIS_BIN = os.environ.get("AEGIS_BIN", os.path.join(PROJECT_ROOT, "build", "aegis"))
OPT_BIN = os.environ.get("OPT_BIN", "/opt/homebrew/opt/llvm/bin/opt")

class TestObliviousArrayScan(unittest.TestCase):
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

    def test_scan_sbox16_u8(self):
        code = 'const pub u8[16] SBOX = [0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15]; fn lookup16(sec u8 idx) -> sec u8 { return SBOX[idx]; }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for good in ['asm sideeffect "", "=r,0"', 'icmp eq i8', 'or i8', 'and i8']:
            self.assertIn(good, ir, f"Expected '{good}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_scan_table_u32(self):
        code = 'const pub u32[8] T32 = [10, 20, 30, 40, 50, 60, 70, 80]; fn lookup32(sec u32 idx) -> sec u32 { return T32[idx]; }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for good in ['asm sideeffect "", "=r,0"', 'icmp eq i32', 'or i32', 'and i32']:
            self.assertIn(good, ir, f"Expected '{good}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_scan_table_u64(self):
        code = 'const pub u64[4] T64 = [1000, 2000, 3000, 4000]; fn lookup64(sec u32 idx) -> sec u64 { return T64[idx]; }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for good in ['asm sideeffect "", "=r,0"', 'or i64', 'and i64']:
            self.assertIn(good, ir, f"Expected '{good}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_scan_local_secret_buffer(self):
        code = 'fn lookup_local(sec u8 idx) -> sec u8 { let sec u8[8] state = [1, 2, 3, 4, 5, 6, 7, 8]; return state[idx]; }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for good in ['asm sideeffect "", "=r,0"', 'or i8']:
            self.assertIn(good, ir, f"Expected '{good}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_scan_boundary_256_elements(self):
        code = 'fn lookup_256(sec u8 idx, pub u8[256] table) -> sec u8 { return table[idx]; }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for good in ['asm sideeffect "", "=r,0"', 'icmp eq', 'or i8']:
            self.assertIn(good, ir, f"Expected '{good}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_scan_oob_safe_zero(self):
        code = 'const pub u8[4] T4 = [1, 2, 3, 4]; fn lookup_oob_safe(sec u8 idx) -> sec u8 { return T4[idx]; }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for good in ['asm sideeffect "", "=r,0"', 'icmp ult i64']:
            self.assertIn(good, ir, f"Expected '{good}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")


if __name__ == "__main__":
    unittest.main()
