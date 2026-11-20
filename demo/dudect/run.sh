#!/usr/bin/env bash
#
# Timing test of the two AES implementations with dudect:
#   1. checks that aes.c and aes.aegis both produce the FIPS-197 ciphertext
#   2. runs dudect on each build, with the plaintext and then the key as the secret
#
# Usage:  ./run.sh [seconds per run]       (default 30; 8 runs in total)
# Needs:  x86-64 Linux, clang, the AEGIS compiler at ../../build/aegis, and curl or wget the
#         first time (to download dudect.h). Set DUDECT_H=/path/to/dudect.h to use a local copy.
#
# dudect (Reparaz, Balasch, Verbauwhede, "Dude, is my code constant time?", DATE 2017) times the
# function on two classes of input, one fixed and one random, and runs Welch's t-test on the
# timings. |t| > 10 means the time depends on the input: a leak. Passing only means no leak was
# found in the time given; it is not a proof of constant time.
#
set -euo pipefail
cd "$(dirname "$0")"
HERE="$PWD"

SECS="${1:-30}"
AEGIS="${AEGIS:-$HERE/../../build/aegis}"
RT="$HERE/../../runtime/aegis_rt.c"
CC="${CC:-clang}"

DUDECT_COMMIT=dc269651fb2567e46755cfb2a13d3875592968b5
DUDECT_SHA256=3fb3b2bd7f9e17ae34b7c92518c1311c67342c56facc80da925d85f121b649da
DUDECT_URL="https://raw.githubusercontent.com/oreparaz/dudect/$DUDECT_COMMIT/src/dudect.h"

[[ "$(uname -m)" == x86_64 ]] || { echo "error: dudect uses rdtsc, x86-64 only"; exit 1; }
command -v "$CC" > /dev/null || { echo "error: $CC not found"; exit 1; }
[[ -x "$AEGIS" ]] || { echo "error: AEGIS compiler not found at $AEGIS (build it first)"; exit 1; }

PIN=()
if command -v taskset > /dev/null; then PIN=(taskset -c 0); fi   # one core: steadier timings

OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT
cd "$OUT"   # the AEGIS compiler writes lexer.log into the working directory

line() { printf '%s\n' "======================================================================"; }

# ---------------------------------------------------------------- dudect.h (official, pinned)
if [[ -z "${DUDECT_H:-}" ]]; then
    DUDECT_H="${XDG_CACHE_HOME:-$HOME/.cache}/aegis/dudect-$DUDECT_COMMIT.h"
    if [[ ! -f "$DUDECT_H" ]]; then
        mkdir -p "$(dirname "$DUDECT_H")"
        echo "Downloading dudect.h ($DUDECT_URL)"
        if command -v curl > /dev/null; then curl -fsSL "$DUDECT_URL" -o "$DUDECT_H.tmp"
        else wget -q "$DUDECT_URL" -O "$DUDECT_H.tmp"; fi
        mv "$DUDECT_H.tmp" "$DUDECT_H"
    fi
fi
if [[ "$(sha256sum "$DUDECT_H" | cut -d' ' -f1)" != "$DUDECT_SHA256" ]]; then
    echo "error: $DUDECT_H is not dudect.h from commit $DUDECT_COMMIT (sha256 mismatch)"
    exit 1
fi
cp "$DUDECT_H" dudect.h

# ---------------------------------------------------------------- builds
echo "Building..."
# AES programs, to check they are correct.
"$CC" -O2 -w "$HERE/aes.c" -o aes_c
"$AEGIS" "$HERE/aes.aegis" -o aes.ll > compile.log 2>&1 || { cat compile.log; exit 1; }
"$CC" -O2 -w aes.ll "$RT" -o aes_aegis

# AES functions only (no main), linked with harness.c.
sed '/^fn main()/,$d' "$HERE/aes.aegis" > aes_core.aegis
"$AEGIS" aes_core.aegis -o core.ll > compile.log 2>&1 || { cat compile.log; exit 1; }
"$AEGIS" aes_core.aegis --simd -o core_simd.ll > compile.log 2>&1 || { cat compile.log; exit 1; }
"$CC" -O0 -w -DNO_MAIN -c "$HERE/aes.c" -o c_O0.o
"$CC" -O2 -w -DNO_MAIN -c "$HERE/aes.c" -o c_O2.o
for v in c_O0.o c_O2.o core.ll core_simd.ll; do
    "$CC" -O2 -w -I. "$HERE/harness.c" "$v" -lm -o "dudect_${v%.*}"
done

# ---------------------------------------------------------------- 1. correctness
echo
line; echo " 1. Both implementations compute AES-128 correctly (FIPS-197 C.1)"; line
PT=00112233445566778899aabbccddeeff
# Key schedule of the FIPS-197 key 000102...0f.
KS=000102030405060708090a0b0c0d0e0fd6aa74fdd2af72fadaa678f1d6ab76feb692cf0b643dbdf1be9bc5006830b3feb6ff744ed2c2c9bf6c590cbf0469bf4147f7f7bc95353e03f96c32bcfd058dfd3caaa3e8a99f9deb50f3af57adf622aa5e390f7df7a69296a7553dc10aa31f6b14f9701ae35fe28c440adf4d4ea9c02647438735a41c65b9e016baf4aebf7ad2549932d1f08557681093ed9cbe2c974e13111d7fe3944a17f307a78b4d2b30c5
EXPECT=69c4e0d86a7b0430d8cdb78070b4c55a
for b in aes_c aes_aegis; do
    got="$(printf '%s\n%s\n' "$PT" "$KS" | "./$b")"
    if [[ "$got" == "$EXPECT" ]]; then mark=ok; else mark=WRONG; fi
    printf '   %-10s -> %s  %s\n' "$b" "$got" "$mark"
done

# ---------------------------------------------------------------- 2. dudect
echo
line; echo " 2. dudect: does the running time depend on the secret? (${SECS}s per run)"; line
printf '   %-20s %-10s %12s %10s   %s\n' build secret measured "max |t|" verdict
printf '   %-20s %-10s %12s %10s   %s\n' ----- ------ -------- ------- -------
run() {   # run <binary> <label>
    local bin="$1" label="$2" secret out rc last meas t verdict
    for secret in plaintext key; do
        set +e
        out="$("${PIN[@]}" "./$bin" "$secret" "$SECS" 2>&1)"
        rc=$?
        set -e
        last="$(grep '^meas:' <<< "$out" | tail -1)"
        meas="$(sed -E 's/^meas: *([0-9.]+) M.*/\1 M/' <<< "$last")"
        t="$(sed -E 's/.*max t: *[+-]?([0-9.]+).*/\1/' <<< "$last")"
        case $rc in
            0) verdict="no leak found" ;;
            1) verdict="LEAK (|t| > 10)" ;;
            *) verdict="error (exit $rc)" ;;
        esac
        printf '   %-20s %-10s %12s %10s   %s\n' "$label" "$secret" "$meas" "$t" "$verdict"
    done
}
run dudect_c_O0      "aes.c -O0"
run dudect_c_O2      "aes.c -O2"
run dudect_core      "aes.aegis"
run dudect_core_simd "aes.aegis --simd"