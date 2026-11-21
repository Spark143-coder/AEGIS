#!/usr/bin/env python3

import os
import subprocess
import tempfile
import unittest

PROJECT_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
AEGIS_BIN = os.environ.get("AEGIS_BIN", os.path.join(PROJECT_ROOT, "build", "aegis"))
OPT_BIN = os.environ.get("OPT_BIN", "/opt/homebrew/opt/llvm/bin/opt")

class TestGlobalVariablesLowering(unittest.TestCase):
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

    def test_global_scalar_u32(self):
        code = 'const pub u32 GLOBAL_VAL = 0x12345678; fn get_global() -> pub u32 { return GLOBAL_VAL; }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for needle in ['@aegis.const.GLOBAL_VAL = constant i32 305419896', 'load i32, ptr @aegis.const.GLOBAL_VAL', 'ret i32']:
            self.assertIn(needle, ir, f"Expected '{needle}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_global_scalar_u8(self):
        code = 'const pub u8 GLOBAL_BYTE = 0xFF; fn get_byte() -> pub u8 { return GLOBAL_BYTE; }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for needle in ['@aegis.const.GLOBAL_BYTE = constant i8 255', 'load i8, ptr @aegis.const.GLOBAL_BYTE', 'ret i8']:
            self.assertIn(needle, ir, f"Expected '{needle}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_global_scalar_u64(self):
        code = 'const pub u64 GLOBAL_QWORD = 0x100000000; fn get_qword() -> pub u64 { return GLOBAL_QWORD; }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for needle in ['@aegis.const.GLOBAL_QWORD = constant i64 4294967296', 'load i64, ptr @aegis.const.GLOBAL_QWORD', 'ret i64']:
            self.assertIn(needle, ir, f"Expected '{needle}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_global_array_u8(self):
        code = 'const pub u8[4] SBOX4 = [1, 2, 3, 4]; fn read_sbox(pub u32 i) -> pub u8 { return SBOX4[i]; }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for needle in ['@aegis.const.SBOX4 = constant [4 x i8] [ i8 1, i8 2, i8 3, i8 4 ]', 'getelementptr [4 x i8], ptr @aegis.const.SBOX4', 'ret i8']:
            self.assertIn(needle, ir, f"Expected '{needle}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_global_array_u32(self):
        code = 'const pub u32[2] K2 = [0x428a2f98, 0x71374491]; fn read_k(pub u32 i) -> pub u32 { return K2[i]; }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for needle in ['@aegis.const.K2 = constant [2 x i32]', 'getelementptr [2 x i32], ptr @aegis.const.K2', 'ret i32']:
            self.assertIn(needle, ir, f"Expected '{needle}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_multiple_globals_interaction(self):
        code = 'const pub u32 C1 = 10;\nconst pub u32 C2 = 20;\nfn combine() -> pub u32 { return C1 + C2; }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for needle in ['@aegis.const.C1 = constant i32 10', '@aegis.const.C2 = constant i32 20', 'add i32', 'ret i32']:
            self.assertIn(needle, ir, f"Expected '{needle}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")


if __name__ == "__main__":
    unittest.main()
