#!/usr/bin/env python3
"""
if-else while for
"""

import os
import subprocess
import tempfile
import unittest

PROJECT_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
AEGIS_BIN = os.environ.get("AEGIS_BIN", os.path.join(PROJECT_ROOT, "build", "aegis"))
OPT_BIN = os.environ.get("OPT_BIN", "/opt/homebrew/opt/llvm/bin/opt")

class TestControlFlowLowering(unittest.TestCase):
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

    def test_if_else_branches(self):
        code = 'fn branch_test(pub bool cond) -> pub u32 { if (cond) { return 100; } else { return 200; } }'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for needle in ['br i1', 'ret i32 100', 'ret i32 200']:
            self.assertIn(needle, ir, f"Expected '{needle}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_if_without_else(self):
        code = 'fn if_only(pub bool cond, pub u32 val) -> pub u32 {\n    let pub u32 x = val;\n    if (cond) {\n        x = x + 10;\n    }\n    return x;\n}'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for needle in ['br i1', 'add i32', 'ret i32']:
            self.assertIn(needle, ir, f"Expected '{needle}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_while_loop_lowering(self):
        code = 'fn while_test(pub u32 n) -> pub u32 {\n    let pub u32 sum = 0;\n    let pub u32 i = 0;\n    while (i < n) {\n        sum = sum + i;\n        i = i + 1;\n    }\n    return sum;\n}'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for needle in ['icmp ult i32', 'br i1', 'add i32', 'ret i32']:
            self.assertIn(needle, ir, f"Expected '{needle}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_for_loop_lowering(self):
        code = 'fn for_test() -> pub u32 {\n    let pub u32 sum = 0;\n    for (let pub u32 i = 0; i < 10; i = i + 1) {\n        sum = sum + i;\n    }\n    return sum;\n}'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for needle in ['icmp ult i32', 'br i1', 'add i32', 'ret i32']:
            self.assertIn(needle, ir, f"Expected '{needle}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_nested_loops(self):
        code = 'fn nested_for() -> pub u32 {\n    let pub u32 total = 0;\n    for (let pub u32 i = 0; i < 3; i = i + 1) {\n        for (let pub u32 j = 0; j < 3; j = j + 1) {\n            total = total + 1;\n        }\n    }\n    return total;\n}'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for needle in ['add i32', 'icmp ult i32', 'ret i32']:
            self.assertIn(needle, ir, f"Expected '{needle}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")

    def test_loop_with_conditional_body(self):
        code = 'fn loop_branch(pub u32 n) -> pub u32 {\n    let pub u32 acc = 0;\n    for (let pub u32 i = 0; i < n; i = i + 1) {\n        if (i == 2) {\n            acc = acc + 10;\n        }\n    }\n    return acc;\n}'
        ir = self._compile_to_llvm(code, extra_args=[])
        self._verify_with_opt(ir)
        for needle in ['icmp eq i32', 'br i1', 'ret i32']:
            self.assertIn(needle, ir, f"Expected '{needle}' in LLVM IR")
        for bad in []:
            self.assertNotIn(bad, ir, f"Forbidden '{bad}' found in LLVM IR")


if __name__ == "__main__":
    unittest.main()
