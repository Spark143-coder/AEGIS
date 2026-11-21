#!/usr/bin/env python3
"""
AEGIS Compiler Test Runner

Usage Examples:
  1. Run all tests across all categories:
     python test_runner.py

  2. Run all tests in a specific category:
     python test_runner.py lexer

  3. Run a specific test file in a category:
     python test_runner.py lexer inp2
     python test_runner.py lexer inp2.aegis

  4. Run a specific test file by name or path (searches all categories):
     python test_runner.py inp2
     python test_runner.py -f inp2
     python test_runner.py --file tests/lexer/inputs/inp2.aegis
"""

import os
import re
import sys
import subprocess
import shutil
import argparse

TESTS_DIR = os.path.dirname(os.path.abspath(__file__))
PROJECT_ROOT = os.path.abspath(os.path.join(TESTS_DIR, ".."))

# Normalize it to the repo-relative path so outputs and expected files are comparable across machines.
_DEBUG_OPEN_RE = re.compile(r"(\[DEBUG\] Successfully opened: ).*/(tests/\S+\.aegis)")

def normalize_output(text: str) -> str:
    return _DEBUG_OPEN_RE.sub(r"\1\2", text)

CANDIDATE_BINS = [
    os.path.join(PROJECT_ROOT, "build", "aegis"),
    os.path.join(PROJECT_ROOT, "aegis"),
    os.path.join(PROJECT_ROOT, "build", "compiler_binary"),
]

AEGIS_BIN = None
for b in CANDIDATE_BINS:
    if os.path.isfile(b) and os.access(b, os.X_OK):
        AEGIS_BIN = b
        break

DEFAULT_CATEGORIES = ["lexer", "parser", "ast", "semantic", "integration", "ir"]

def run_ir() -> tuple[int, int]:
    print("=== Category: ir ===")
    print("Running tests... Will take time (~10s)...")
    ir_runner = os.path.join(TESTS_DIR, "ir", "run_all_ir_tests.py")
    if not os.path.isfile(ir_runner):
        print("Error: tests/ir/run_all_ir_tests.py not found.")
        return 0, 0
    env = os.environ.copy()
    if AEGIS_BIN:
        env["AEGIS_BIN"] = AEGIS_BIN
    proc = subprocess.run([sys.executable, ir_runner], cwd=PROJECT_ROOT, env=env, capture_output=True, text=True)
    out = (proc.stdout + "\n" + proc.stderr).strip()
    print(out)
    m = re.search(r"Ran (\d+) tests.*?\n\n(OK|FAILED)", out, re.DOTALL)
    total = int(m.group(1)) if m else 0
    passed = total if (proc.returncode == 0) else 0
    print(f"Category ir: {passed}/{total} passed.\n")
    return passed, total

def run_category(category: str, target_file: str = None) -> tuple[int, int]:
    if category == "ir":
        return run_ir()
    cat_dir = os.path.join(TESTS_DIR, category)
    inputs_dir = os.path.join(cat_dir, "inputs")
    outputs_dir = os.path.join(cat_dir, "outputs")
    expected_dir = os.path.join(cat_dir, "expected")

    if not os.path.isdir(inputs_dir):
        return 0, 0

    os.makedirs(inputs_dir, exist_ok=True)
    os.makedirs(outputs_dir, exist_ok=True)
    os.makedirs(expected_dir, exist_ok=True)

    test_files = sorted([f for f in os.listdir(inputs_dir) if f.endswith(".aegis")])

    # Filter for single file if specified
    if target_file:
        clean_target = os.path.basename(target_file)
        if not clean_target.endswith(".aegis"):
            clean_target += ".aegis"
        test_files = [f for f in test_files if f == clean_target]
        if not test_files:
            return 0, 0

    if not test_files:
        return 0, 0

    print(f"=== Category: {category} ({len(test_files)} tests) ===")
    passed = 0
    total = len(test_files)

    for filename in test_files:
        test_name = os.path.splitext(filename)[0]
        input_path = os.path.join(inputs_dir, filename)
        output_path = os.path.join(outputs_dir, f"{test_name}.out")
        expected_path = os.path.join(expected_dir, f"{test_name}.exp")
        log_file_path = os.path.join(PROJECT_ROOT, "lexer.log")

        # 1. Clean root log file
        if os.path.exists(log_file_path):
            os.remove(log_file_path)

        # 2. Run Compiler
        process = subprocess.run([AEGIS_BIN, input_path], cwd=PROJECT_ROOT, capture_output=True, text=True)

        if process.returncode != 0:
            print(f"FAILED (Exit code {process.returncode}): {filename}")
            if process.stdout.strip():
                print("--- STDOUT ---")
                print(process.stdout.strip())
            if process.stderr.strip():
                print("--- STDERR ---")
                print(process.stderr.strip())
            print()

        if category == "lexer":
            if not os.path.exists(log_file_path):
                print(f"FAIL: {filename} — lexer.log was not generated.")
                continue
            
            shutil.copy(log_file_path, output_path)
            with open(output_path, "r") as f:
                actual_log = f.read().strip()
            os.remove(log_file_path)
        else:
            # For parser, ast, and semantic, capture the terminal output
            actual_log = process.stdout.strip()
            if process.stderr.strip():
                # If there are semantic errors, append them
                actual_log += "\n" + process.stderr.strip()

            actual_log = normalize_output(actual_log)
            with open(output_path, "w") as f:
                f.write(actual_log)

        # 4. Check if we have an expected file to compare against
        if not os.path.exists(expected_path):
            print(f"UNVERIFIED: {filename}")
            print(f"Log saved to: outputs/{test_name}.out")
            continue

        # 5. Compare (expected files may embed absolute paths, normalize both)
        with open(expected_path, "r") as f:
            expected_log = normalize_output(f.read().strip())

        if actual_log == expected_log:
            print(f"PASS: {filename}")
            passed += 1
        else:
            print(f"FAIL: {filename}")
            print(f"Mismatch detected! Compare outputs/{test_name}.out with expected/{test_name}.exp\n")

    print(f"Category {category}: {passed}/{total} passed.\n")
    return passed, total

def run():
    parser = argparse.ArgumentParser(description="AEGIS Compiler Test Runner")
    parser.add_argument("category", nargs="?", default=None, help="Category name (e.g. lexer, parser) or file name")
    parser.add_argument("file", nargs="?", default=None, help="Specific file name (e.g. inp2 or inp2.aegis)")
    parser.add_argument("-f", "--file", dest="flag_file", help="Specific file name or path")

    args = parser.parse_args()

    if not AEGIS_BIN:
        print("Error: Could not locate compiled 'aegis' executable.")
        sys.exit(1)

    print(f"Using executable: {AEGIS_BIN}\n")

    target_file = args.file or args.flag_file
    categories = DEFAULT_CATEGORIES

    if args.category:
        cat_dir = os.path.join(TESTS_DIR, args.category)
        if os.path.isdir(cat_dir):
            categories = [args.category]
        elif not target_file:
            # If the positional argument isn't a directory, treat it as a target file
            target_file = args.category

    total_passed = 0
    total_tests = 0

    for cat in categories:
        passed, total = run_category(cat, target_file=target_file)
        total_passed += passed
        total_tests += total

    print("=" * 50)
    print(f"Overall Results: {total_passed}/{total_tests} fully verified tests passed across {len(categories)} categories.")
    print("=" * 50)

if __name__ == "__main__":
    run()