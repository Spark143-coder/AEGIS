#!/usr/bin/env python3

import os
import subprocess
import tempfile
import unittest

PROJECT_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
AEGIS_BIN = os.environ.get("AEGIS_BIN", os.path.join(PROJECT_ROOT, "build", "aegis"))
OPT_BIN = os.environ.get("OPT_BIN", "/opt/homebrew/opt/llvm/bin/opt")

class TestFunctionsAndCallsLowering(unittest.TestCase):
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

    def test_direct_function_call(self):
        code = 'fn callee(pub u32 x, pub u32 y) -> pub u32 {\n    return x + y;\n}\nfn caller(pub u32 a) -> pub u32 {\n    return callee(a, 10);\n}'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for needle in ['call i32 @callee(i32', 'ret i32']:
            self.assertIn(needle, ir, f"Expected '{needle}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_void_function(self):
        code = 'fn no_op(pub u32 x) {\n}\nfn run_void() {\n    no_op(42);\n}'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for needle in ['call void @no_op(i32 42)', 'ret void']:
            self.assertIn(needle, ir, f"Expected '{needle}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_array_parameter_by_reference(self):
        code = 'fn modify_arr(pub u32[4] arr) {\n    arr[0] = 77;\n}\nfn call_with_arr() -> pub u32 {\n    let pub u32[4] a = [1, 2, 3, 4];\n    modify_arr(a);\n    return a[0];\n}'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for needle in ['define void @modify_arr(ptr %p.arr)', 'call void @modify_arr(ptr', 'ret i32']:
            self.assertIn(needle, ir, f"Expected '{needle}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_nested_function_calls(self):
        code = 'fn inc(pub u32 x) -> pub u32 { return x + 1; }\nfn run_nested() -> pub u32 {\n    return inc(inc(inc(0)));\n}'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for needle in ['call i32 @inc(i32 0)', 'call i32 @inc(i32 %t1)', 'call i32 @inc(i32 %t2)', 'ret i32']:
            self.assertIn(needle, ir, f"Expected '{needle}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_c_entry_main_lowering(self):
        code = 'fn main() {\n}'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for needle in ['define i32 @main()', 'ret i32 0']:
            self.assertIn(needle, ir, f"Expected '{needle}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")


if __name__ == "__main__":
    unittest.main()
