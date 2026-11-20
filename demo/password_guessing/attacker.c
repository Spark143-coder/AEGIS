/*
 * ATTACKER - recovers the PIN using ONLY timing.
 *
 * The attacker never reads the PIN. It can only call check_password(guess) and
 * measure how long the call takes (CPU cycles).
 *
 * Idea (works against any early-exit comparison):
 *   Recover the PIN left to right. At each position, try all byte values with
 *   the already-recovered prefix in front. The correct byte makes the victim's
 *   loop run one step further before it exits, so that guess takes measurably
 *   longer. Pick the slowest byte, lock it in, move to the next position.
 *
 * The SAME binary logic is linked against:
 *   - the C victim      (early exit)   -> PIN fully recovered
 *   - the AEGIS victim  (constant time) -> timing is flat, recovery fails
 *
 * Build/run instructions are in the comment at the bottom of this file.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <x86intrin.h>

#define PIN_LEN 18

/* Provided by the victim translation unit (C or AEGIS-compiled). */
extern bool check_password(const uint8_t guess[PIN_LEN]);

static inline uint64_t cpucycles(void)
{
    unsigned aux;
    return __rdtscp(&aux);
}

/* MINIMUM call time for one guess, measured with serializing fences.
 *
 * Every real call runs at the hardware's steady-state speed PLUS whatever an
 * interrupt or the scheduler stole from it. Those only ever ADD time, so the
 * smallest sample over many tries is the clean, interrupt-free floor. That
 * floor is reproducible and differs between candidates by exactly the extra
 * per-byte work the victim did before its early exit - so it separates the
 * correct byte from the wrong ones with almost no noise, even under load.
 *
 * The lfence barriers stop the CPU from reordering the timed call out from
 * between the two rdtscp reads, which (without them) can make a longer call
 * look spuriously short and wreck the minimum. */
static uint64_t min_cycles(const uint8_t *guess, int trials)
{
    uint64_t best = (uint64_t)-1;
    for (int t = 0; t < trials; t++) {
        _mm_lfence();
        uint64_t t0 = cpucycles();
        _mm_lfence();
        check_password(guess);
        _mm_lfence();
        uint64_t t1 = cpucycles();
        _mm_lfence();
        uint64_t d = t1 - t0;
        if (d < best) best = d;
    }
    return best;
}

/* Recover one byte at `pos`, given the already-locked-in prefix in `recovered`.
 *
 * Why voting: the CPU's clock speed drifts (turbo ramps up and down), so a
 * wrong byte measured while the clock is slow can look slower than the correct
 * byte measured while the clock is fast. A single global minimum is therefore
 * fragile. But within ONE fast sweep of all 256 candidates the clock barely
 * moves, so the correct byte (which makes the victim do one extra byte of work)
 * wins THAT sweep. We run many sweeps and take the byte that wins most of them;
 * the few sweeps caught mid-clock-change are outvoted. */
static int recover_byte(const uint8_t *recovered, int pos, int *winner_votes)
{
    enum { ROUNDS = 25, TRIALS_PER = 50 };
    int votes[256] = {0};
    uint8_t g[PIN_LEN];

    for (int r = 0; r < ROUNDS; r++) {
        uint64_t best_t = 0;
        int      best_b = 0;
        for (int b = 0; b < 256; b++) {
            memcpy(g, recovered, PIN_LEN);
            g[pos] = (uint8_t)b;
            uint64_t t = min_cycles(g, TRIALS_PER);   /* one quick sweep */
            if (t > best_t) { best_t = t; best_b = b; }
        }
        votes[best_b]++;                              /* this sweep's winner */
    }

    int bb = 0;
    for (int b = 1; b < 256; b++)
        if (votes[b] > votes[bb]) bb = b;
    *winner_votes = votes[bb];
    return bb;
}

int main(void)
{
    uint8_t recovered[PIN_LEN] = {0};

    printf("Phase 1 - recover bytes 0..%d by TIMING only:\n\n", PIN_LEN - 2);

    /* The final byte can't be found by timing: once bytes 0..N-2 match, the
     * victim does identical work on the last byte and returns either way. So
     * timing recovers the first N-1 bytes; phase 2 brute-forces the single
     * remaining byte. That already collapses the search from 256^N to 256^1. */
    for (int pos = 0; pos < PIN_LEN - 1; pos++) {
        int votes = 0;
        int best_byte = recover_byte(recovered, pos, &votes);

        recovered[pos] = (uint8_t)best_byte;
        printf("  position %2d -> 0x%02x '%c'   (won %2d / 25 timing sweeps)\n",
               pos, best_byte,
               (best_byte >= 32 && best_byte < 127) ? best_byte : '?', votes);
    }

    printf("\n  bytes so far: \"");
    for (int i = 0; i < PIN_LEN - 1; i++)
        putchar((recovered[i] >= 32 && recovered[i] < 127) ? recovered[i] : '?');
    printf("?\"  (last byte still unknown)\n\n");

    printf("Phase 2 - brute-force the 1 remaining byte via the yes/no result\n");
    printf("          (256 tries, the same answer any login gives back):\n\n");
    bool cracked = false;
    for (int b = 0; b < 256; b++) {
        recovered[PIN_LEN - 1] = (uint8_t)b;
        if (check_password(recovered)) { cracked = true; break; }
    }

    printf("Recovered bytes: ");
    for (int i = 0; i < PIN_LEN; i++) printf("%02x ", recovered[i]);
    printf("\nRecovered ASCII: \"");
    for (int i = 0; i < PIN_LEN; i++)
        putchar((recovered[i] >= 32 && recovered[i] < 127) ? recovered[i] : '?');
    printf("\"\n\n");

    if (cracked)
        printf(">>> SUCCESS: timing leaked the PIN; search cut from 256^%d to 256.\n",
               PIN_LEN);
    else
        printf(">>> FAILED: timing gave no usable signal; PIN NOT recovered.\n");

    return 0;
}

/*
 * HOW TO RUN
 * ----------
 * From this directory (demo/password_timing/).
 *
 * First, the two victims are real standalone login programs - run them on their
 * own and they print the verdict:
 *
 *   clang -O2 password_check.c -o password_check
 *   ./password_check Secr3t!9                         # Password correct
 *   ./password_check wrongpass                         # Password incorrect
 *
 *   ../../build/aegis password.aegis -o password.ll
 *   clang password.ll ../../runtime/aegis_rt.c -o password_login
 *   echo 5365637233742139 | ./password_login           # true  (Secr3t!9 -> correct)
 *   echo 1122334455667788 | ./password_login           # false (incorrect)
 *
 * Now the timing attack. The attacker links each victim's check_password() and
 * times it. We rebuild each victim WITHOUT its main() so attacker.c's main wins:
 *
 *   # 1. C victim (leaks). -DAEGIS_ATTACK drops its main():
 *   clang -O2 -DAEGIS_ATTACK -c password_check.c -o password_check.o
 *   clang -O2 attacker.c password_check.o -o attack_c
 *   ./attack_c            # ~4s; recovers "AEGIS lwk da best!"   (taskset -c 0 optional)
 *
 *   # 2. AEGIS victim (safe), SAME attacker. AEGIS has no preprocessor, so we
 *   #    rename its main() in the IR instead of dropping it:
 *   ../../build/aegis password.aegis -o password.ll
 *   sed 's/@main(/@aegis_login_main(/' password.ll > password_fn.ll
 *   clang -O2 -c password_fn.ll -o password_aegis.o
 *   clang -O2 attacker.c password_aegis.o ../../runtime/aegis_rt.c -o attack_aegis
 *   ./attack_aegis        # timing flat -> FAILED
 *
 *   # 3. (optional) AEGIS rejects a secret-branching check at compile time:
 *   #    putting `if (guess[i] != PASSWORD[i]) { ... }` on sec data in the
 *   #    .aegis file is a compile error - try it and see.
 */
