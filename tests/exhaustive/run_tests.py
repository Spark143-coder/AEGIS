#!/usr/bin/env python3
"""
AEGIS Exhaustive Test Suite Runner

Runs all tests in tests/exhaustive/inputs/ through the AEGIS compiler,
validates syntax/semantic outputs against tests/exhaustive/expected/,
and verifies LLVM IR generation for valid programs with clang-15.

Usage:
    python3 run_tests.py
    python3 run_tests.py --generate-expected
    python3 run_tests.py <pattern>
"""

import os
import re
import sys
import subprocess
import argparse

SUITE_DIR = os.path.dirname(os.path.abspath(__file__))
PROJECT_ROOT = os.path.abspath(os.path.join(SUITE_DIR, "..", ".."))

INPUTS_DIR = os.path.join(SUITE_DIR, "inputs")
OUTPUTS_DIR = os.path.join(SUITE_DIR, "outputs")
EXPECTED_DIR = os.path.join(SUITE_DIR, "expected")

AEGIS_BIN = os.path.join(PROJECT_ROOT, "build", "aegis")

_DEBUG_OPEN_RE = re.compile(r"(\[DEBUG\] Successfully opened: ).*/(tests/exhaustive/\S+\.aegis)")

def normalize_output(text: str) -> str:
    return _DEBUG_OPEN_RE.sub(r"\1\2", text.strip())

def main():
    parser = argparse.ArgumentParser(description="AEGIS Exhaustive Test Runner")
    parser.add_argument("filter", nargs="?", default="", help="Optional filter substring for test filename")
    parser.add_argument("--generate-expected", action="store_true", help="Generate or update .exp files from actual runs")
    parser.add_argument("--check-llvm", action="store_true", default=True, help="Verify LLVM IR validity with clang-15 for positive tests")
    args = parser.parse_args()

    if not os.path.isfile(AEGIS_BIN) or not os.access(AEGIS_BIN, os.X_OK):
        print(f"Error: AEGIS binary not found or not executable at {AEGIS_BIN}")
        sys.exit(1)

    os.makedirs(OUTPUTS_DIR, exist_ok=True)
    os.makedirs(EXPECTED_DIR, exist_ok=True)

    test_files = sorted([f for f in os.listdir(INPUTS_DIR) if f.endswith(".aegis")])
    if args.filter:
        test_files = [f for f in test_files if args.filter in f]

    print(f"=== Running Exhaustive Test Suite ({len(test_files)} tests) ===")
    print(f"Compiler: {AEGIS_BIN}\n")

    passed_count = 0
    total_count = len(test_files)
    llvm_verified = 0

    for filename in test_files:
        test_name = os.path.splitext(filename)[0]
        input_path = os.path.join(INPUTS_DIR, filename)
        output_path = os.path.join(OUTPUTS_DIR, f"{test_name}.out")
        expected_path = os.path.join(EXPECTED_DIR, f"{test_name}.exp")
        ll_output_path = os.path.join(OUTPUTS_DIR, f"{test_name}.ll")
        is_negative = "_fail" in filename

        # Run AEGIS compiler
        run_cmd = [AEGIS_BIN, input_path, "-o", ll_output_path]
        proc = subprocess.run(run_cmd, cwd=PROJECT_ROOT, capture_output=True, text=True)

        # Combine stdout and stderr
        actual_output = proc.stdout.strip()
        if proc.stderr.strip():
            actual_output = (actual_output + "\n" + proc.stderr.strip()).strip()

        actual_norm = normalize_output(actual_output)

        with open(output_path, "w") as f:
            f.write(actual_norm + "\n")

        # Handle generating expected
        if args.generate_expected or not os.path.exists(expected_path):
            with open(expected_path, "w") as f:
                f.write(actual_norm + "\n")
            print(f"[GEN-EXP] {filename}")
            passed_count += 1
            continue

        with open(expected_path, "r") as f:
            expected_norm = normalize_output(f.read())

        if actual_norm != expected_norm:
            print(f"[FAIL-DIFF] {filename}")
            print(f"  Diff outputs/{test_name}.out with expected/{test_name}.exp")
            continue

        # Check expected pass/reject status
        if is_negative and proc.returncode == 0:
            print(f"[FAIL-UNEXPECTED-PASS] {filename}: Negative test compiled successfully with return code 0!")
            continue
        elif not is_negative and proc.returncode != 0:
            print(f"[FAIL-UNEXPECTED-REJECT] {filename}: Positive test failed with return code {proc.returncode}!")
            continue

        # LLVM IR validation for positive tests
        if not is_negative and args.check_llvm and os.path.exists(ll_output_path):
            clang_cmd = ["clang-15", "-c", ll_output_path, "-o", "/dev/null", "-Wno-override-module"]
            clang_proc = subprocess.run(clang_cmd, capture_output=True, text=True)
            if clang_proc.returncode != 0:
                print(f"[FAIL-LLVM] {filename}: Generated LLVM IR failed clang verification!")
                print("  " + clang_proc.stderr.strip()[:150])
                continue
            llvm_verified += 1

        passed_count += 1
        tag = "REJECTED (as expected)" if is_negative else "PASSED & LLVM VERIFIED"
        print(f"PASS: {filename:42s} [{tag}]")

    print("\n" + "=" * 60)
    print(f"Exhaustive Test Suite Summary: {passed_count}/{total_count} passed.")
    print(f"LLVM IR Verified on {llvm_verified} positive tests.")
    print("=" * 60)

    if passed_count != total_count:
        sys.exit(1)

if __name__ == "__main__":
    main()
