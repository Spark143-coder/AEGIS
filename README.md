# AEGIS: A Security-Typed Constant-Time Compiler

## What is AEGIS?

AEGIS is a compiler for a constant-time domain-specific language (CTDSL). It is built for writing secure cryptographic code. 

Standard languages allow secret data to control branches and memory addresses. This leaks secrets through CPU timing and cache side-channel attacks. AEGIS solves this problem at compile time.

The language uses a two-level security lattice:
* `pub`: Public data (loop counters, public keys, nonces).
* `sec`: Secret data (private keys, plaintext, cipher states).

Key guarantees:
* Secret data cannot control branches (`if`, `while`).
* Secret data cannot be used as array write indices.
* Secret table lookups are compiled into constant-time oblivious memory scans.
* Stack frames are automatically scrubbed on function exit.

---

## Directory Structure

```
AEGIS/
├── src/               # Compiler source code
│   ├── lexer/         # Flex token scanner (lexer.l)
│   ├── parser/        # Bison grammar parser (parser.yy)
│   ├── ast/           # AST node representations
│   ├── semantic/      # Type checker and secrecy analysis
│   ├── codegen/       # LLVM IR code generator
│   └── main.cpp       # Compiler CLI entry point
├── runtime/           # C runtime library (I/O, formatting)
├── tests/             # Test suites and golden outputs
├── demo/              # Side-channel attack demos (cache timing)
├── docs/              # Language specification and whitepaper
└── CMakeLists.txt     # CMake build configuration
```

---

## Compiler Workflow

The compiler translates AEGIS source files into hardened LLVM IR through five stages:

1. **Lexer (`src/lexer/`)**:
   * Reads raw source code characters from `.aegis` files or standard input.
   * Matches keywords (`pub`, `sec`, `let`, `const`), operators, comments, and literals using Flex.
   * Tracks line and column positions to provide precise source locations for syntax and error messages.

2. **Parser (`src/parser/`)**:
   * Consumes tokens and checks program syntax using a Bison LALR grammar.
   * Verifies grammatical rules for variable declarations, function definitions, control loops, and expressions.
   * Builds a structured, hierarchical Abstract Syntax Tree (AST) representing the full program.

3. **Semantic Analyzer (`src/semantic/`)**:
   * Performs type checking and manages scoped symbol tables for variables and functions.
   * Enforces the two-level secrecy lattice (`pub` and `sec`). It strictly forbids secret-dependent branches (`if`, `while`) and secret-indexed array writes.
   * Validates array bounds, prevents variable shadowing, and ensures secret data is only converted to public through explicit `declassify()` calls.

4. **Code Generator (`src/codegen/`)**:
   * Traverses the validated AST and emits target-independent LLVM IR.
   * Converts secret memory lookups into constant-time oblivious memory scans to eliminate cache-timing attacks.
   * Generates branchless arithmetic, inserts inline assembly fences to block unsafe compiler optimizations, and emits automatic stack zeroing on function exit.

5. **Runtime Library (`runtime/`)**:
   * Compiled as a standalone C static library (`libaegis_rt.a`) linked alongside the generated LLVM IR.
   * Provides I/O builtins (`print`, `print_hex`, `read`, `read_hex`) for both scalar values and arrays.
   * Enforces safe I/O behavior by refusing to print secret data directly and handling hexadecimal formatting without leaking data.

---

## Testing

The project has tests for every stage of the pipeline:

* **Output Tests**:
  Runs tests for the lexer, parser, AST, semantic analyzer, and end-to-end integration against golden `.exp` files:
  ```bash
  python3 tests/run_tests.py
  ```

* **CLI & Unit Tests**:
  Validates CLI argument handling and literal constant folding:
  ```bash
  AEGIS_BIN=$(pwd)/build/aegis python3 tests/cli/test_arguments.py
  AEGIS_BIN=$(pwd)/build/aegis python3 tests/folding/test_literal_folding.py
  ```

* **Side-Channel Verification**:
  * **Cache Timing Demo**: Demonstrates cache leaks in standard C vs zero leak in AEGIS:
    ```bash
    bash demo/cache_timing/run.sh
    ```
  * **Dudect Timing Evaluation**: Statistically proves constant-time execution using Welch's $t$-test.

---

## Setup and How to Run

### 1. Prerequisites

Install the required tools and libraries (Ubuntu / Debian):

```bash
sudo apt update
sudo apt install -y build-essential cmake clang flex bison libspdlog-dev libfmt-dev python3
```

### 2. Build Instructions

Clone the repository and build using CMake:

```bash
# Navigate to the project root
cd AEGIS

# Create and enter the build directory
mkdir -p build
cd build

# Configure the project
cmake ..

# Compile the compiler and runtime library
cmake --build .
```

This produces:
* The compiler executable: `build/aegis`
* The runtime static library: `build/libaegis_rt.a`

---

### 3. Running the Compiler

#### Compile to LLVM IR:
```bash
./build/aegis path/to/program.aegis -o output.ll
```

#### Print LLVM IR directly to terminal:
```bash
./build/aegis path/to/program.aegis --emit-llvm
```

---

### 4. Creating an Executable

To run your compiled program, link the generated `.ll` file with the AEGIS runtime library:

```bash
# 1. Compile AEGIS source to LLVM IR
./build/aegis tests/misc/aes.aegis -o aes.ll

# 2. Compile and link with the AEGIS runtime using Clang
clang -O2 aes.ll build/libaegis_rt.a -o aes_program

# 3. Run the executable
./aes_program
```

---

### 5. Running the Cache Attack Demo

You can run the end-to-end cache side-channel benchmark:

```bash
bash demo/cache_timing/run.sh
```
