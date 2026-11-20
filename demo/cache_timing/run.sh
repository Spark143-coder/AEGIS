#!/usr/bin/env bash
set -euo pipefail

SECRET="${1:-173}"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"

# 1. Compile AEGIS kernel to LLVM IR
"$REPO_ROOT/build/aegis" "$SCRIPT_DIR/cache_victim.aegis" -o /tmp/cache_victim.ll > /dev/null

# 2. Compile and link with C benchmark
clang -O2 -Wno-override-module /tmp/cache_victim.ll "$SCRIPT_DIR/cache_demo.c" -o /tmp/cache_demo

# 3. Run pinned to core 0
taskset -c 0 /tmp/cache_demo "$SECRET"
