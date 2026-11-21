#!/usr/bin/env python3
"""
Test runner for all structured IR tests in tests/ir/
Discovers and executes all test suites across the IR subdirectories.
"""

import os
import sys
import unittest

def run():
    ir_dir = os.path.dirname(os.path.abspath(__file__))
    project_root = os.path.abspath(os.path.join(ir_dir, "..", ".."))
    default_aegis = os.path.join(project_root, "build", "aegis")
    if "AEGIS_BIN" not in os.environ and os.path.isfile(default_aegis):
        os.environ["AEGIS_BIN"] = default_aegis

    suite = unittest.TestSuite()
    subdirs = [
        "arithmetic",
        "array_equality",
        "branchless",
        "casting",
        "control_flow",
        "functions",
        "globals",
        "oblivious_scan",
        "stack_unrolling",
        "zeroization",
    ]
    for sub in subdirs:
        sub_path = os.path.join(ir_dir, sub)
        if os.path.isdir(sub_path):
            sub_suite = unittest.TestLoader().discover(start_dir=sub_path, pattern="test_*.py")
            suite.addTests(sub_suite)

    runner = unittest.TextTestRunner(verbosity=2)
    result = runner.run(suite)
    if not result.wasSuccessful():
        sys.exit(1)

if __name__ == "__main__":
    run()
