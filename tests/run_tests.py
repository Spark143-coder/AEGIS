#!/usr/bin/env python3
import os
import re
import sys
import subprocess
import shutil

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

DEFAULT_CATEGORIES = ["lexer", "parser", "ast", "semantic", "integration"]

def run_category(category: str) -> tuple[int, int]:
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

        # 5. Compare (expected files may embed the absolute path of the
        # machine that generated them, so normalize both sides)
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
    if not AEGIS_BIN:
        print("Error: Could not locate compiled 'aegis' executable.")
        sys.exit(1)

    print(f"Using executable: {AEGIS_BIN}\n")

    categories = [sys.argv[1]] if len(sys.argv) > 1 else DEFAULT_CATEGORIES
    total_passed = 0
    total_tests = 0

    for cat in categories:
        passed, total = run_category(cat)
        total_passed += passed
        total_tests += total

    print("=" * 50)
    print(f"Overall Results: {total_passed}/{total_tests} fully verified tests passed across {len(categories)} categories.")
    print("=" * 50)

if __name__ == "__main__":
    run()
