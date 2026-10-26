#!/usr/bin/env python3
import os
import sys
import subprocess
import shutil

TESTS_DIR = os.path.dirname(os.path.abspath(__file__))
PROJECT_ROOT = os.path.abspath(os.path.join(TESTS_DIR,".."))
INPUTS_DIR = os.path.join(TESTS_DIR,"lexer","inputs")
OUTPUTS_DIR = os.path.join(TESTS_DIR,"lexer","outputs")
EXPECTED_DIR = os.path.join(TESTS_DIR,"lexer","expected") # The source of truth

CANDIDATE_BINS = [
    os.path.join(PROJECT_ROOT,"build","aegis"),
    os.path.join(PROJECT_ROOT,"aegis"),
    os.path.join(PROJECT_ROOT,"build","compiler_binary"),
]

AEGIS_BIN = None
for b in CANDIDATE_BINS:
    if os.path.isfile(b) and os.access(b,os.X_OK):
        AEGIS_BIN = b
        break

def run():
    if not AEGIS_BIN:
        print("Error: Could not locate compiled 'aegis' executable.")
        sys.exit(1)

    print(f"Using executable: {AEGIS_BIN}\n")
    
    # Ensure all directories exist
    os.makedirs(INPUTS_DIR,exist_ok=True)
    os.makedirs(OUTPUTS_DIR,exist_ok=True)
    os.makedirs(EXPECTED_DIR,exist_ok=True)

    test_files = sorted([f for f in os.listdir(INPUTS_DIR) if f.endswith(".aegis")])
    if not test_files:
        print(f"No .aegis files found in {INPUTS_DIR}.")
        return

    passed = 0
    total = len(test_files)

    for filename in test_files:
        test_name = os.path.splitext(filename)[0]
        input_path = os.path.join(INPUTS_DIR,filename)
        output_path = os.path.join(OUTPUTS_DIR,f"{test_name}.out")
        expected_path = os.path.join(EXPECTED_DIR,f"{test_name}.exp")
        log_file_path = os.path.join(PROJECT_ROOT,"lexer.log")

        # 1. Clean root log file
        if os.path.exists(log_file_path):
            os.remove(log_file_path)

        # 2. Run Compiler
        process = subprocess.run([AEGIS_BIN,input_path],cwd=PROJECT_ROOT,capture_output=True,text=True)
        
        if process.returncode != 0:
            print(f"FAILED (Exit code {process.returncode}): {filename}")
            if process.stdout.strip():
                print("--- STDOUT ---")
                print(process.stdout.strip())
            if process.stderr.strip():
                print("--- STDERR ---")
                print(process.stderr.strip())
            print()

        if not os.path.exists(log_file_path):
            print(f"FAIL: {filename} — lexer.log was not generated.")
            continue

        # 3. Always copy the root log into the outputs directory
        shutil.copy(log_file_path,output_path)

        # Read the newly generated output
        with open(output_path,"r") as f:
            actual_log = f.read().strip()

        # Clean up the root log immediately after copying
        os.remove(log_file_path)

        # 4. Check if we have an expected file to compare against
        if not os.path.exists(expected_path):
            print(f"UNVERIFIED: {filename}")
            print(f"Log saved to: outputs/{test_name}.out")
            continue

        # 5. Compare
        with open(expected_path,"r") as f:
            expected_log = f.read().strip()

        if actual_log == expected_log:
            print(f"PASS: {filename}")
            passed += 1
        else:
            print(f"FAIL: {filename}")
            print(f"Mismatch detected! Compare outputs/{test_name}.out with expected/{test_name}.expected\n")

    print(f"\nResults: {passed}/{total} fully verified tests passed.")

if __name__ == "__main__":
    run()