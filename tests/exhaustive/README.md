# Exhaustive set of tests

## Directory Structure

```
tests/exhaustive/
├── inputs/            # 157 .aegis source files (137 positive tests, 20 negative tests)
├── expected/          # 157 .exp files with expected compiler output & AST/error dumps
├── outputs/           # Captured outputs and generated LLVM IR (.ll)
├── run_tests.py       # Test runner script with LLVM IR verification via clang-15
└── README.md          # Documentation and test matrix
```

---

## Running the Suite

To run all 157 tests:
```bash
python3 tests/exhaustive/run_tests.py
```

To regenerate expected outputs:
```bash
python3 tests/exhaustive/run_tests.py --generate-expected
```

---

## Execution Summary

- **Total Tests**: 157
- **Passed**: 157 / 157 (100% match)
- **Positive Feature Tests**: 137 (compiled cleanly and generated LLVM IR validated with `clang-15`)
- **Negative Security & Semantic Tests**: 20 (correctly rejected with precise error messages)
- **Crashes / Segfaults**: 0

---

## Feature Coverage Across the 157 Tests

### 1. Types & Literals (Tests 01–08)
- Primitives (`bool`, `u8`, `u16`, `u32`, `u64`, `u128`) and literal representations.
- 128-bit unsigned integer arithmetic, bitwise AND, and shift operations.
- Character literals (`'A'`, `'\n'`, `'\t'`, `'\\'`) as aliases for `u8`.
- Widening casts (`u8 -> u16 -> u32 -> u64 -> u128`) and explicit narrowing casts.
- Secrecy preservation during casts (`sec u8 as u32` remains `sec u32`).
- Rejection of illegal `sec -> pub` cast without `declassify`.
- Rejection of integer-to-bool casting.

### 2. Declarations, Immutability & Globals (Tests 09–14)
- Global compile-time constant scalars and lookup tables (S-boxes).
- Rejection of mutable globals (globals must be `const`).
- Local `const` immutability enforcement.
- Rejection of uninitialized scalar variables (`let pub u32 x;`).
- Zero-initialization of declared arrays (`let pub u32[4] arr;`).

### 3. Operators & Expressions (Tests 15–24)
- Arithmetic operators (`+`, `-`, `*`, `/`, `%`) on public scalars.
- Bitwise operators (`&`, `|`, `^`, `~`, `<<`, `>>`).
- Relational comparisons (`<`, `<=`, `>`, `>=`, `==`, `!=`).
- Rejection of chained comparisons `a == b == c` (non-associative).
- Logical operators (`&&`, `||`, `!`) on public booleans.
- Rejection of `&&` and `||` on secret booleans (timing side channel avoidance).
- Branchless ternary selection operator (`cond ? a : b`).
- Whole-array constant-time equality check (`arr1 == arr2`) and inequality check.
- Secret array constant-time equality yielding `sec bool`.

### 4. Control Flow & Scoping (Tests 25–34)
- Standard public conditional branching `if (cond) { ... } else { ... }`.
- Public single-branch `if (cond) { ... }`.
- Rejection of secret conditions in `if` and `while` branches.
- Bounded `for` loops with loop induction variables.
- Missing return detection and void return validation.
- Scope shadowing rejections (inner variable shadowing outer variable or parameter).

### 5. Security & Side-Channel Enforcement (Tests 35–41)
- Rejection of variable-latency hardware division and modulo on secret operands.
- Rejection of implicit secret-to-public leakage.
- Rejection of array writes using secret indices (`table[sec_idx] = val`).
- Oblivious lookup multiplexer tree lowering for tables $\le 256$ elements.
- Rejection of secret index lookups on tables $> 256$ elements.

### 6. Intrinsics & I/O Primitives (Tests 42–52)
- Scalar and array `declassify(...)`.
- `len(arr)` intrinsic evaluating to compile-time constant integer.
- Bitwise rotations `rotl(v, n)` and `rotr(v, n)`.
- Constant-time arithmetic: `ct_mul`, `ct_div`, and `ct_rem` on secrets.
- In-place memory wiping: `zeroize(arr)` on secret arrays.
- Rejection of `zeroize` on public arrays.
- Console output: `print` and `print_hex`.
- Console input: `read` and `read_hex` for scalars and array buffers.

### 7. Classic Cryptographic Kernels (Tests 53–57)
- **ChaCha20** quarter-round kernel using state array and `rotl`.
- **Speck** block cipher round function (`rotr`, `rotl`, XOR, add).
- **SipHash** 64-bit round function with multiple rotations.
- Constant-time branchless multiplexer word selection.
- **Curve25519** constant-time conditional swap (`cswap`).

### 8. Bitwise Algorithms & Math Tricks (Tests 058–083)
- 32-bit bit reversal (`058_bit_reverse_u32`).
- Branchless absolute difference (`059_branchless_abs_diff_u32`).
- Branchless value clamping (`060_branchless_clamp_u32`).
- Simultaneous min/max calculation (`061_branchless_min_max_u32`).
- Parity tree with XOR folding (`062_parity_tree_u32`).
- Count trailing zeros step (`063_count_trailing_zeros_step`).
- Popcount using parallel bitwise masks (`064_popcount_bitwise_u32`).
- Morton space-filling curve 16-to-32 bit interleaving (`065_interleave_bits_u16_to_u32`).
- Composite rotations on 64-bit words (`066_composite_rotations_u64`).
- Splitting and recombining `u128` from/to two `u64` words (`067_u128_split_and_combine`).
- 128-bit compound bitwise math (`068_u128_bit_ops`).
- Gray code encoder and decoder (`069_gray_code_encode_decode`).
- Rounding up to the next power of two (`070_next_power_of_two_u32`).
- Power-of-two predicate test (`071_is_power_of_two_u32`).
- Average without overflow `(x & y) + ((x ^ y) >> 1)` (`072_average_without_overflow`).
- Byte swap 64-bit endianness conversion (`073_byte_swap_u64`).
- Bitfield extract and insert with bitmasks (`074_bitfield_extract_insert`).
- Polynomial rolling hash step (`075_synthetic_polynomial_step`).
- CRC-16 step with polynomial division (`076_synthetic_crc16_step`).
- 32-bit Fibonacci LFSR step (`077_synthetic_lfsr_32`).
- Linear Congruential PRNG step (`078_synthetic_lcg_prng`).
- Xorshift32 PRNG step (`079_synthetic_xorshift32`).
- SplitMix64 PRNG step (`080_synthetic_splitmix64`).
- Synthetic Feistel round (`081_synthetic_feistel_round`).
- Substitution-Permutation Network S-box lookup (`082_synthetic_spn_round`).
- Sponge permutation round step (`083_synthetic_sponge_perm`).

### 9. Array Manipulations & Multi-Precision Arithmetic (Tests 084–108)
- In-place array reversal (`084_array_in_place_reverse_u32`).
- Circular array shift left (`085_array_circular_shift_left`).
- Array cumulative prefix sums (`086_array_prefix_sum_u32`).
- Vector dot product on public arrays (`087_array_vector_dot_product`).
- Vector dot product on secret array (`088_array_secret_dot_product`).
- Elementwise array XOR (`089_array_elementwise_xor`).
- Running differences array transformation (`090_array_running_difference`).
- Packing four `u8` bytes into `u32` (`091_array_pack_4_u8_to_u32`).
- Unpacking `u32` word into four `u8` bytes (`092_array_unpack_u32_to_4_u8`).
- Packing two `u32` into `u64` (`093_array_pack_2_u32_to_u64`).
- Unpacking `u64` into two `u32` words (`094_array_unpack_u64_to_2_u32`).
- Branchless array index search (`095_array_find_index_branchless`).
- Counting element occurrences in array (`096_array_count_matches`).
- Branchless conditional array copy (`097_array_conditional_copy`).
- Pairwise array element swap (`098_array_pairwise_swap`).
- Matrix-vector multiplication 4x4 (`099_array_matrix_vector_mult_4x4`).
- Matrix transpose 4x4 (`100_array_transposition_4x4`).
- 256-bit multi-precision BigNum addition with carry (`101_bignum_add_4limb`).
- 256-bit multi-precision BigNum subtraction with borrow (`102_bignum_sub_4limb`).
- Multi-limb shift left by 1 bit (`103_bignum_shift_left_1`).
- Multi-limb shift right by 1 bit (`104_bignum_shift_right_1`).
- Array Hamming distance calculation (`105_array_hamming_distance`).
- Constant-time all-zero array predicate (`106_array_all_zero_predicate`).
- Filling array with constant value (`107_array_fill_constant`).
- Interleaving two arrays into one (`108_array_interleave_two`).

### 10. Oblivious Tables & Advanced Control Flow (Tests 109–133)
- Oblivious lookups across power-of-two table sizes: 4, 8, 32, 64, 128 (`109–113`).
- Oblivious lookup with dynamically computed secret index (`114_oblivious_lookup_computed_index`).
- Cascaded nested oblivious table lookups (`115_oblivious_lookup_nested`).
- Oblivious lookup indexed by `sec bool` (`116_oblivious_lookup_secret_bool`).
- Chained `ct_mul`, `ct_div`, `ct_rem` on `u16` and `u64` (`117–118`).
- Wiping multiple secret buffers (`119_zeroize_multiple_buffers`).
- Local secret buffer allocation and zeroization inside loops (`120_zeroize_local_in_loop`).
- Nested `while` loops for 2D matrix traversal (`121_control_flow_nested_while_public`).
- 3-level nested `for` loops for tensor accumulation (`122_control_flow_nested_for_3levels`).
- 4-level nested ternary expressions (`123_control_flow_chained_ternary_complex`).
- Multi-branch if-else ladder (`124_control_flow_if_else_ladder_u32`).
- Direct recursive countdown (`125_recursion_direct_countdown`).
- Recursive Euclidean GCD (`126_recursion_direct_euclidean_gcd`).
- Mutual recursion without forward declarations (`127_recursion_mutual_is_even_odd`).
- Multi-function call pipeline (`128_function_call_pipeline_4fn`).
- Variable scoping in independent branches (`129_scoping_nested_blocks_unique_vars`).
- Array equality check directly as `if` condition (`130_array_equality_in_if_condition`).
- Array equality comparison on 1-element arrays (`131_array_equality_with_empty_or_1elem`).
- `len(arr)` as dynamic loop termination bound (`132_intrin_len_in_for_loop_bound`).
- `len(arr)` in complex constant-folded arithmetic (`133_intrin_len_in_arithmetic_expr`).

### 11. State Machines, Protocols, Encoders & Vectors (Tests 134–157)
- IPv4 packet header checksum calculation (`134_packet_header_checksum_ipv4`).
- Protocol header flags and length validation (`135_packet_validator_flags`).
- Simulated ring buffer head/tail pointer update (`136_ring_buffer_indices_sim`).
- Variable-length quantity (Varint) encoder (`137_varint_encode_step`).
- Varint decoder (`138_varint_decode_step`).
- Run-length encoding streak counter (`139_run_length_count_step`).
- Base64 3-byte chunk to 4-character encoding (`140_base64_encode_chunk`).
- Branchless hexadecimal ASCII character to nibble decoding (`141_hex_decode_nibble_branchless`).
- Byte to hexadecimal ASCII encoding (`142_hex_encode_byte`).
- UTF-8 leading byte sequence length classification (`143_utf8_byte_length_classify`).
- Cellular Automaton Rule 30 generation step (`144_cellular_automaton_rule30`).
- Cellular Automaton Rule 110 generation step (`145_cellular_automaton_rule110`).
- Fletcher-16 modular checksum (`146_synthetic_fletcher16`).
- Adler-32 modular checksum (`147_synthetic_adler32`).
- CRC-32 table-driven update step (`148_synthetic_crc32_table_step`).
- 64-bit bitwise branchless multiplexer (`149_bitwise_multiplexer_64bit`).
- Branchless conditional negation in unsigned arithmetic (`150_constant_time_conditional_negate`).
- Branchless conditional addition (`151_constant_time_conditional_add`).
- SIMD vector addition on 16-element arrays (`152_simd_vector_add_16`).
- SIMD vector bitwise XOR on 16-element arrays (`153_simd_vector_xor_16`).
- SIMD vector element masking (`154_simd_vector_mask_16`).
- Console I/O arithmetic pipeline (`155_io_read_print_pipeline`).
- Console hex array processing pipeline (`156_io_read_hex_array_process`).
- Multi-function cryptographic block cipher engine with key schedule, rounds, and zeroize (`157_multi_function_crypto_engine`)
