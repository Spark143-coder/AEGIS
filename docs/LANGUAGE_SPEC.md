# Language Specification: AEGIS

This document defines the formal grammar, type system, operators, and compiler constraints for AEGIS.

## 1. Type System

### 1.1 Secrecy Lattice
Every type has a security qualifier from a two level lattice:

$$\text{pub} \sqsubseteq \text{sec}$$

* `pub`: Public data (loop counters, public keys, nonces, configuration flags).
* `sec`: Secret data (private keys, plaintext, intermediate cipher states).

### 1.2 Primitive Types

| Type | Bit Width | Description |
| :--- | :--- | :--- |
| `bool` | 1 | Boolean logical value (`true`, `false`) |
| `u8` | 8 | Unsigned 8 bit integer (`0` to `255`). `char` is an alias. |
| `u16` | 16 | Unsigned 16 bit integer (`0` to `65535`) |
| `u32` | 32 | Unsigned 32 bit integer (`0` to $2^{32}-1$) |
| `u64` | 64 | Unsigned 64 bit integer (`0` to $2^{64}-1$) |
| `u128` | 128 | Unsigned 128 bit integer (`0` to $2^{128}-1$) |

### 1.3 Composite Types

Arrays have fixed, compile time constant sizes:

```c
pub u8[16]
sec u8[32]
sec u32[8]
sec u64[4]
```

Rules:
* Array size must be a compile time constant integer literal.
* Dynamic memory allocation, heap structures, and variable length arrays are excluded from the language.
* Array indexing with constant out of bounds offsets produces a compile error.

### 1.4 Type Casting (`as`)

Width conversions use the `as` operator:

```c
let pub u32 wide = (small_byte as u32);
let sec u64 low = (wide_val as u64);
```

Rules:
* Casting converts integer bit width (zero extension or truncation).
* Secrecy is strictly preserved across casts: `(sec u8 as u32)` produces `sec u32`.
* Casting cannot modify secrecy: `(sec u32 as pub u32)` is a compile error. Only `declassify()` can change secrecy.

### 1.5 Scoping, Shadowing, and Initialization
* **Lexical Block Scoping:** Variables declared within curly braces `{ ... }` exist only within that block scope. Accessing a variable outside its declaring block produces a compile error.
* **Variable Shadowing:** Declaring a variable with the same name as an identifier in an enclosing scope is forbidden and produces a compile error.
* **Initialization:** Scalar variables must be initialized upon declaration. Uninitialized scalar reads produce a compile error. Local stack arrays declared without an initializer list are automatically zero initialized by the compiler upon allocation.
* **Variable Mutability:** Variables declared with `let` are mutable by default. Declarations created with `const` define immutable read only values.

## 2. Syntax and Grammar

### 2.1 Comments
AEGIS supports both single line and multi line comments:

```c
// This is a single line comment

/* This is a multi line comment
   spanning multiple lines */
```

### 2.2 Variable and Constant Declarations
Variables are declared using `let`. Constants are declared using `const`.

```c
let <secrecy> <type> <identifier> = <expression>;
let <secrecy> <type>[<size>] <identifier>;
let <secrecy> <type>[<size>] <identifier> = [ <expr>, ... ];

const <secrecy> <type> <identifier> = <literal>;
const <secrecy> <type>[<size>] <identifier> = [ <literal>, ... ];
```

Examples:
```c
let pub u32 counter = 0;
let sec u8 key_byte = 0xFF;
let sec u8[16] round_key;
let sec u32[4] state = [ 0x61707865, 0x33323062, 0x79622d32, 0x6b206574 ];

const pub u8[256] SBOX = [ 0x63, 0x7c, /* ... */ ];
const pub u32[64] K = [ 0x428a2f98, 0x71374491, /* ... */ ];
```

Array elements are assigned using index syntax:
```c
state[index] = new_value;
```
Rules:
* Array assignment indices must be `pub` integers.
* Compound assignment operators (such as `+=`, `-=`, `^=`, `&=`, `|=`) and whole array assignments (`arr1 = arr2`) are excluded from the grammar. Modifications are written using explicit evaluation and element indexing (whole array equality comparison `arr1 == arr2` is supported).

### 2.3 Function Declaration
```c
fn <name>(<param_list>) -> <return_secrecy> <return_type> {
    <statements>
    return <expression>;
}
```

Rules:
* Functions returning no value omit the return arrow.
* Return types are scalar only. Array results are written into an array parameter supplied by the caller.
* Primitive scalar parameters (`bool`, `u8`, `u16`, `u32`, `u64`, `u128`) are passed by value in CPU registers.
* Fixed size array parameters (`T[N]`) are automatically passed by reference under the hood. Modifying an array parameter modifies the caller array in place with zero memory copying.
* Pointers, address of operators, and reference types do not exist in the language.

Example:
```c
fn process_block(pub u32 block_id, sec u8[16] key, sec u8[16] out) {
    for (let pub u32 i = 0; i < 16; i = i + 1) {
        out[i] = key[i];
    }
}
```

### 2.4 Control Flow

#### For Loops
```c
for (<init>; <condition>; <update>) {
    <statements>
}
```
Example:
```c
for (let pub u32 i = 0; i < 16; i = i + 1) {
    // loop body
}
```
Semantics:
* The initialization clause declares or initializes a loop counter (for example, `let pub u32 i = 0`).
* The condition expression must evaluate to type `pub bool` (for example, `i < 16`). Looping on `sec bool` is a compile error.
* The update expression modifies a variable (for example, `i = i + 1`).
* Standard loops with compile time bounds and monotonic increments guarantee deterministic, fixed execution cycle counts.

#### While Loops
```c
while (<condition>) {
    <statements>
}
```
Rule: The condition expression must have type `pub bool`. Looping on `sec bool` is a compile error.

#### Loop Control
The keywords `break` and `continue` are excluded from the language to ensure constant iteration counts and eliminate timing side channels.

#### If Else Conditionals
```c
if (<condition>) {
    <statements>
} else {
    <statements>
}
```
Rule: The condition expression must have type `pub bool`. Branching on `sec bool` is a compile error.

#### Ternary Selection
```c
<condition> ? <expression_true> : <expression_false>
```
Rules:
* Permitted on `sec bool`. Compiles branchlessly via bitwise selection with an inline assembly optimization barrier.
* Secrecy propagation equation:
$$\tau(\text{cond} \ ? \ a : b) = \tau(\text{cond}) \sqcup \tau(a) \sqcup \tau(b)$$
If `cond` is secret, the result is unconditionally marked `sec`.

## 3. Operators and Taint Propagation

### 3.1 Arithmetic and Bitwise Operators

Secrecy propagation rule:
$$\tau(a \odot b) = \tau(a) \sqcup \tau(b)$$

An operation produces `sec` if either operand is `sec`.

| Operator | Allowed Operands | Result Type | Compiler Rule |
| :--- | :--- | :--- | :--- |
| `+`, `-` | Any integer pair | Matching integer width | Always constant cycle latency |
| `*` | Any integer pair | Matching integer width | Constant cycle on desktop x86/ARM64. For embedded chips with variable latency multipliers, use `ct_mul`. |
| `&`, `\|`, `^` | Any integer pair | Matching integer width | Always 1 cycle latency |
| `~` | Single integer | Same as operand | Inverts bits |
| `/`, `%` | `pub` integers only | `pub` integer | Forbidden on `sec` operands |

For software division intrinsics `ct_div(a, b)` and `ct_rem(a, b)`, dividing by zero returns zero branchlessly without triggering CPU hardware exceptions or runtime traps.

The `&` operator represents binary bitwise AND exclusively. Unary address of operators do not exist.

### 3.2 Shift and Rotate Operators

| Operator | Left Operand | Right Operand (Shift Amount) | Compiler Rule |
| :--- | :--- | :--- | :--- |
| `<<`, `>>` | `pub` or `sec` integer | `pub` integer only | Forbidden if shift amount is `sec` |
| `rotl`, `rotr` | `pub` or `sec` integer | `pub` integer only | Circular bitwise rotation |

Shift and rotation amounts must be public integers. Shifting or rotating by a secret amount is strictly forbidden.

### 3.3 Relational and Logical Operators

| Operator | Operands | Result Type | Compiler Rule |
| :--- | :--- | :--- | :--- |
| `==`, `!=` | Integers or fixed size arrays `T[N]` | `sec bool` if any operand is `sec` | Lowered to branchless bitwise difference across all elements without early exit |
| `<`, `<=`, `>`, `>=` | Integers | `sec bool` if any operand is `sec` | Lowered to branchless sign bit extraction |
| `&&`, `\|\|` | `pub bool` only | `pub bool` | Forbidden on `sec bool` |
| `!` | `pub bool` or `sec bool` | Same secrecy | Inverts boolean branchlessly |

*Rule on Array Equality:*
Evaluating `arr1 == arr2` or `arr1 != arr2` requires matching array types and dimensions (`T[N]`). The compiler automatically expands the comparison into an unrolled branchless difference accumulation across all $N$ elements:
$$\text{diff} = \bigvee_{i=0}^{N-1} (\text{arr1}[i] \oplus \text{arr2}[i])$$
The expression evaluates to $(\text{diff} == 0)$ for equality and $(\text{diff} \ne 0)$ for inequality. If either array contains `sec` elements, the resulting boolean is unconditionally `sec bool`. Early exit optimizations are forbidden, eliminating timing side channels commonly introduced by standard library `memcmp`.

### 3.4 Array Indexing and Bounds Safety

```c
let val = table[index];
```

* **Constant Indices:** If `index` is a compile time constant integer literal and `index >= N`, the compiler rejects the program with a compile error.
* **Public Dynamic Indices:** When indexed by a public variable, standard memory loads are emitted. For standard bounded loops (`for (let pub u32 i = 0; i < N; i = i + 1)`), bounds safety is guaranteed by construction.
* **Secret Dynamic Indices:**
  * If table length $N \le 256$ elements: automatically lowered to an oblivious linear multiplexer scan.
  * If table length $N > 256$ elements: compile error.
  * **Out of Bounds Rule for Secrets:** In the oblivious multiplexer scan, if a secret index exceeds $N - 1$, no element matches the scan predicate ($sec\_idx == k$), and the expression safely evaluates to `0` without conditional branching or timing leakage.

## 4. Built In Intrinsics and Memory Invariants

### 4.1 Intrinsics Table

| Function | Signature | Semantics |
| :--- | :--- | :--- |
| `declassify(x)` | `sec T -> pub T` | Explicit cast from secret to public |
| `len(arr)` | `T[N] -> pub u32` | Returns compile time constant array length N |
| `ct_mul(a, b)` | `(sec uN, sec uN) -> sec uN` | Constant time software shift and add multiplication |
| `ct_div(a, b)` | `(sec uN, sec uN) -> sec uN` | Constant time software division |
| `ct_rem(a, b)` | `(sec uN, sec uN) -> sec uN` | Constant time software remainder |
| `rotl(x, n)` | `(sec uN, pub u32) -> sec uN` | Constant time circular left rotation |
| `rotr(x, n)` | `(sec uN, pub u32) -> sec uN` | Constant time circular right rotation |
| `zeroize(buf)` | `sec T[N] -> void` | Explicit non prunable memory scrubbing across any array type |
| `read(x)` | `T -> void` | Reads a number or boolean into a variable or array element |
| `read_hex(x)` | `T or T[N] -> void` | Reads hex digits into a variable, array element, or whole array |
| `print(x, ...)` | `pub T -> void` | Prints booleans, numbers, and arrays |
| `print_hex(x, ...)` | `pub T -> void` | Prints numbers and arrays in hexadecimal |

*Rule on Branchless Selection:* The ternary operator `cond ? a : b` is a first class constant time operator lowered branchlessly with an optimization barrier. Operations such as conditional copy, conditional swap, minimum, and maximum are written directly using `? :` without requiring runtime helper libraries or pointer references.

*Rule on Printing:* Both `print` and `print_hex` strictly require `pub` arguments. Passing a `sec` value without an explicit `declassify()` produces a compile error.

*Rule on Declassification:* The `declassify` intrinsic accepts both scalar types (`sec T -> pub T`) and fixed size arrays (`sec T[N] -> pub T[N]`).

### 4.2 Automatic Epilogue Zeroization Invariant

The compiler enforces an automatic memory zeroization invariant at function exit:
* All local temporary stack buffers allocated with the `sec` qualifier within the function frame are automatically tracked. Caller allocated return value slots are strictly preserved.
* Before every return instruction (`ret`), the compiler automatically emits non prunable memory wipe instructions wrapped with an inline assembly clobber.
* This guarantees that local secret variables and expanded round keys are erased from RAM upon function return without requiring manual developer calls to `zeroize()`.

## 5. Reference Examples

### 5.1 Constant Time Token Verification
```c
fn verify_token(pub u8[16] input, sec u8[16] secret) -> pub bool {
    // Array equality evaluates branchlessly across all 16 bytes without early exit
    let sec bool matches = (input == secret);
    return declassify(matches);
}
```

### 5.2 AES S Box Substitution (Auto Oblivious)
```c
const pub u8[256] SBOX = [ 0x63, 0x7c, 0x77, 0x7b, /* 256 entries */ ];

fn sub_bytes(pub u8[16] state, sec u8[16] round_key, sec u8[16] output) {
    for (let pub u32 i = 0; i < 16; i = i + 1) {
        let sec u8 idx = state[i] ^ round_key[i];
        output[i] = SBOX[idx];
    }
}
```

### 5.3 Poly1305 Block Multiplication (128 Bit Arithmetic)
```c
fn poly1305_mul_add(sec u64 h0, sec u64 r0, pub u64 m0) -> sec u64 {
    let sec u128 sum = (h0 as u128) + (m0 as u128);
    let sec u128 prod = sum * (r0 as u128);
    let sec u64 low = prod as u64;
    return low;
}
```

### 5.4 ChaCha20 Quarter Round
```c
fn chacha_quarter_round(sec u32[16] state, pub u32 a, pub u32 b, pub u32 c, pub u32 d) {
    state[a] = state[a] + state[b];
    state[d] = rotl(state[d] ^ state[a], 16);

    state[c] = state[c] + state[d];
    state[b] = rotl(state[b] ^ state[c], 12);

    state[a] = state[a] + state[b];
    state[d] = rotl(state[d] ^ state[a], 8);

    state[c] = state[c] + state[d];
    state[b] = rotl(state[b] ^ state[c], 7);
}
```

### 5.5 Constant Time Coordinate Swap (Curve25519)
```c
fn ct_swap_coordinates(sec bool bit, sec u64[4] x2, sec u64[4] x3) {
    for (let pub u32 i = 0; i < 4; i = i + 1) {
        let sec u64 tmp2 = bit ? x3[i] : x2[i];
        let sec u64 tmp3 = bit ? x2[i] : x3[i];
        x2[i] = tmp2;
        x3[i] = tmp3;
    }
}
```

## 6. Compiler Usage and Runtime

### 6.1 Command Line
```sh
aegis <input.aegis> [--emit-llvm] [--simd] [-o <output.ll>]
```
* The compiler emits textual LLVM IR (`-o` writes it to a file, `--emit-llvm` also prints it), which is then compiled and linked with `clang`.
* `--simd` (opt in, x86 SSSE3): secret lookups into `u8` tables of at most 256 entries with `u8` indices are lowered with 128 bit `pshufb` byte shuffles instead of the scalar scan. The table is still read in full, in the same order, on every lookup.
* A file without `fn main()` compiles to plain functions that a C program can call directly. Scalars are passed by value and arrays as pointers to their first element.

### 6.2 Runtime Library
The I/O intrinsics are implemented in `runtime/aegis_rt.c` (header `runtime/aegis_rt.h`; CMake also builds it as `libaegis_rt.a`). Any program that uses `read`, `read_hex`, `print`, or `print_hex` must be linked with it:
```sh
aegis prog.aegis -o prog.ll
clang prog.ll runtime/aegis_rt.c -o prog
```
I/O formats:
* `read(x)`: one whitespace separated token. Numbers are decimal or `0x` hex; booleans are `true`/`false`/`1`/`0`.
* `read_hex(x)`: for a scalar or array element, one token of 1 to 2·W/8 hex digits (optional `0x`). For a whole array, exactly 2·W/8 hex digits per element; whitespace between digits is ignored.
* `print(a, b, ...)`: arguments separated by one space, followed by a newline. Booleans print as `true`/`false`, numbers in decimal, arrays as `[1, 2, 3]`.
* `print_hex(a, b, ...)`: each value as zero padded lowercase hex of its full width; array elements are concatenated (`print_hex` of a `u8[4]` prints 8 hex digits).
* Malformed or out of range input stops the program with an `aegis runtime:` error message.

### 6.3 Reserved Names
* `read`, `read_hex`, `print`, and `print_hex` are keywords and cannot be used as function or variable names.
* Function names starting with `aegis_` are reserved for the runtime library and produce a compile error.
