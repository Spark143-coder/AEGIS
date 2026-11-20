#!/usr/bin/env bash
#
# Builds and runs the whole timing-attack demo automatically:
#   1. both victims as standalone login programs (print the verdict)
#   2. the timing attacker vs the C victim      -> recovers the password
#   3. the timing attacker vs the AEGIS victim  -> fails (constant time)
#
# Usage:  ./run.sh          (from demo/password_timing/)
# Needs:  clang, and the built AEGIS compiler at ../../build/aegis
#
set -euo pipefail
cd "$(dirname "$0")"

AEGIS=../../build/aegis
RT=../../runtime/aegis_rt.c
CC=${CC:-clang}
CFLAGS="-O2"

# Prefer pinning to one core for steadier timings; fall back if taskset is absent.
PIN=""
if command -v taskset >/dev/null 2>&1; then PIN="taskset -c 0"; fi

# Build everything in a scratch dir so the source folder stays clean.
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT

command -v "$CC" >/dev/null 2>&1 || { echo "error: $CC not found"; exit 1; }
[ -x "$AEGIS" ] || { echo "error: AEGIS compiler not found at $AEGIS (build it first)"; exit 1; }

line() { printf '%s\n' "============================================================"; }

line; echo " 1. The two victims are standalone login programs"; line

echo "-- C login (password_check.c) --"
$CC $CFLAGS password_check.c -o "$OUT/password_check"
printf "   \$ ./password_check 'AEGIS lwk da best!'  -> "; "$OUT/password_check" "AEGIS lwk da best!" || true
printf '   $ ./password_check hunter2              -> '; "$OUT/password_check" hunter2  || true

echo "-- AEGIS login (password.aegis) --"
$AEGIS password.aegis -o "$OUT/password.ll" >/dev/null 2>&1
$CC $CFLAGS -Wno-override-module "$OUT/password.ll" "$RT" -o "$OUT/password_login"
printf '   $ echo 414547...7421 | ./password_login  -> '   # "AEGIS lwk da best!"
echo 4145474953206c776b206461206265737421 | "$OUT/password_login"
printf '   $ echo 112233...1122 | ./password_login  -> '   # wrong
echo 112233445566778899aabbccddeeff001122 | "$OUT/password_login"

echo
line; echo " 2. Timing attacker vs the C victim (early exit) -> LEAKS"; line
$CC $CFLAGS -DAEGIS_ATTACK -c password_check.c -o "$OUT/victim_c.o"
$CC $CFLAGS attacker.c "$OUT/victim_c.o" -o "$OUT/attack_c"
$PIN "$OUT/attack_c"

echo
line; echo " 3. SAME attacker vs the AEGIS victim (constant time) -> SAFE"; line
# AEGIS has no preprocessor: rename its main() in the IR so attacker.c's main wins.
sed 's/@main(/@aegis_login_main(/' "$OUT/password.ll" > "$OUT/password_fn.ll"
$CC $CFLAGS -Wno-override-module -c "$OUT/password_fn.ll" -o "$OUT/victim_aegis.o"
$CC $CFLAGS attacker.c "$OUT/victim_aegis.o" "$RT" -o "$OUT/attack_aegis"
$PIN "$OUT/attack_aegis"
