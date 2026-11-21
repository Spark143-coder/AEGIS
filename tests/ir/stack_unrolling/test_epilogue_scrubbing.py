#!/usr/bin/env python3
"""
when stack returns, it should zeroize all secret arrays

idk why it uses
    store volatile i8 0, ptr %t0
    %t1 = getelementptr i8, ptr %v.local_key.1, i64 56
for elements less than 65 elements and this
    call void @llvm.memset.p0.i64()
for elements greater than 65. why 64? optimization?

line 823ish codegen.cpp
constexpr std::size_t kScrubUnrollLimit = 64;
"""

import os
import subprocess
import tempfile
import unittest

PROJECT_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
AEGIS_BIN = os.environ.get("AEGIS_BIN", os.path.join(PROJECT_ROOT, "build", "aegis"))
OPT_BIN = os.environ.get("OPT_BIN", "/opt/homebrew/opt/llvm/bin/opt")

class TestEpilogueScrubbingLowering(unittest.TestCase):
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

    def test_epilogue_single_sec_scalar(self):
        code = 'fn test_sec_scalar(pub u32 x) -> pub u32 { let sec u32 secret_temp = 0xAA; return x + declassify(secret_temp); }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for good in ['store volatile i32 0, ptr %v.secret_temp', 'call void asm sideeffect "", "r,~{memory}"', 'ret i32']:
            self.assertIn(good, ir, f"Expected '{good}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_epilogue_sec_buf_u8(self):
        code = 'fn test_sec_buf(pub u8 x) -> pub u8 { let sec u8[8] local_key; return x; }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for good in ['store volatile i8 0', 'call void asm sideeffect "", "r,~{memory}"', 'ret i8']:
            self.assertIn(good, ir, f"Expected '{good}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_epilogue_sec_param_wipe(self):
        code = 'fn test_sec_param(sec u32 key, pub u32 pub_val) -> pub u32 { return pub_val; }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for good in ['store volatile i32 0, ptr %p.key.addr', 'call void asm sideeffect "", "r,~{memory}"']:
            self.assertIn(good, ir, f"Expected '{good}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_epilogue_multiple_returns(self):
        code = 'fn test_multi_ret(pub bool cond, sec u32 s) -> pub u32 { let sec u32 temp = s; if (cond) { return 1; } else { return 2; } }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for good in ['store volatile i32 0, ptr %v.temp', 'call void asm sideeffect "", "r,~{memory}"']:
            self.assertIn(good, ir, f"Expected '{good}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_epilogue_preserves_public_stack(self):
        code = 'fn test_pub_stack(pub u32 x) -> pub u32 { let pub u32 normal_temp = x + 10; let sec u32 secret_temp = 42; return normal_temp + declassify(secret_temp); }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for good in ['store volatile i32 0, ptr %v.secret_temp']:
            self.assertIn(good, ir, f"Expected '{good}' in LLVM IR")
        for bad in ['store volatile i32 0, ptr %v.normal_temp']:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_epilogue_preserves_return_value(self):
        code = 'fn test_ret_value(sec u32 s) -> sec u32 { let sec u32 r = s + 1; return r; }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for good in ['ret i32 %t', 'call void asm sideeffect "", "r,~{memory}"']:
            self.assertIn(good, ir, f"Expected '{good}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")


if __name__ == "__main__":
    unittest.main()
