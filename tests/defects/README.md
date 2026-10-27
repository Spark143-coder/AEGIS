# AEGIS Compiler: Implementation Defects & Failure Showcases

This directory contains standalone, minimal `.aegis` reproduction files showcasing the implementation defects, crashes, memory leaks, and specification discrepancies identified during testing.

## Summary of Showcase Files

| File | Defect Demonstrated | Severity | Command to Reproduce |
|---|---|---|---|
| [`fail1_crash_large_array_size.aegis`](file:///home/rupesh/compilers/project/AEGIS/tests/defects/fail1_crash_large_array_size.aegis) | **Fatal Parser Crash**: `std::out_of_range` abort (`SIGABRT`) | **CRITICAL** | `./build/aegis tests/defects/fail1_crash_large_array_size.aegis` |
| [`fail2_hex_array_size_zero.aegis`](file:///home/rupesh/compilers/project/AEGIS/tests/defects/fail2_hex_array_size_zero.aegis) | **Hex Dimension Bug**: `0x10` parsed as 0 | **HIGH** | `./build/aegis tests/defects/fail2_hex_array_size_zero.aegis` |
| [`fail3_lexer_swallows_invalid_char.aegis`](file:///home/rupesh/compilers/project/AEGIS/tests/defects/fail3_lexer_swallows_invalid_char.aegis) | **Silent Error Swallow**: Lexer drops `@` and exits 0 | **HIGH** | `./build/aegis tests/defects/fail3_lexer_swallows_invalid_char.aegis` |
| [`fail4_asan_leak_syntax_error.aegis`](file:///home/rupesh/compilers/project/AEGIS/tests/defects/fail4_asan_leak_syntax_error.aegis) | **LeakSanitizer Violation**: Memory leak on syntax error | **HIGH** | `./build/aegis tests/defects/fail4_asan_leak_syntax_error.aegis` |
| [`fail5_secret_bool_logical_and.aegis`](file:///home/rupesh/compilers/project/AEGIS/tests/defects/fail5_secret_bool_logical_and.aegis) | **Side-Channel Vulnerability**: `&&` allowed on `sec bool` | **HIGH** | `./build/aegis tests/defects/fail5_secret_bool_logical_and.aegis` |
| [`fail6_array_return_type.aegis`](file:///home/rupesh/compilers/project/AEGIS/tests/defects/fail6_array_return_type.aegis) | **Grammar Omission**: Spec Example 2.3 syntax error | **MEDIUM** | `./build/aegis tests/defects/fail6_array_return_type.aegis` |
| [`fail7_boolean_literals_undeclared.aegis`](file:///home/rupesh/compilers/project/AEGIS/tests/defects/fail7_boolean_literals_undeclared.aegis) | **Missing Tokens**: `true`/`false` treated as variables | **MEDIUM** | `./build/aegis tests/defects/fail7_boolean_literals_undeclared.aegis` |

## Quick Execution Script

Run all defect showcase files:
```bash
for f in tests/defects/fail*.aegis; do
    echo "=================================================="
    echo "Running: $f"
    ./build/aegis "$f" 2>&1 || true
    echo ""
done
```

