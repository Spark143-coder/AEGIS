#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <x86intrin.h>

#define N_ELEMS  256
#define LINES    32     // 256 * 8 bytes = 2048 bytes = 32 x 64-byte cache lines
#define TRIALS   500

extern uint64_t victim_lookup(const uint64_t tbl[N_ELEMS], uint32_t idx);

// Standard C version: no branches at all, just a normal table lookup.
__attribute__((noinline))
static uint64_t c_lookup(const uint64_t tbl[N_ELEMS], uint32_t idx) {
    return tbl[idx & 255u];
}

// Page-aligned table so line k holds exact elements [8*k .. 8*k + 7]
static uint64_t TABLE[N_ELEMS] __attribute__((aligned(4096)));

static int cmp_u64(const void *a, const void *b) {
    uint64_t x = *(const uint64_t *)a;
    uint64_t y = *(const uint64_t *)b;
    return (x > y) - (x < y);
}

static uint64_t measure_reload(const volatile uint64_t *addr) {
    unsigned aux = 0;
    _mm_lfence();
    uint64_t t0 = __rdtscp(&aux);
    (void)*addr;
    _mm_lfence();
    uint64_t t1 = __rdtscp(&aux);
    return t1 - t0;
}

static void run_attack(const char *label,
                       uint64_t (*victim)(const uint64_t *, uint32_t),
                       volatile uint32_t secret_idx) {
    static uint64_t samples[LINES][TRIALS];
    volatile uint64_t sink = 0;

    for (int t = 0; t < TRIALS; ++t) {
        // 1. Evict all 32 cache lines from L1/L2/L3
        for (int line = 0; line < LINES; ++line) {
            _mm_clflush(&TABLE[line * 8]);
        }
        _mm_mfence();
        _mm_lfence();

        // 2. Run victim on the secret index
        sink ^= victim(TABLE, secret_idx);
        _mm_mfence();
        _mm_lfence();

        // 3. Reload every cache line in scrambled order (17 is coprime to 32)
        //    to defeat the hardware stride prefetcher
        for (int i = 0; i < LINES; ++i) {
            int line = ((i * 17) + 13) & (LINES - 1);
            samples[line][t] = measure_reload(&TABLE[line * 8]);
        }
    }

    double avg[LINES];
    uint64_t med[LINES], sorted_med[LINES];
    int best_line = 0;
    for (int line = 0; line < LINES; ++line) {
        uint64_t sum = 0;
        for (int t = 0; t < TRIALS; ++t) sum += samples[line][t];
        avg[line] = (double)sum / TRIALS;

        qsort(samples[line], TRIALS, sizeof(uint64_t), cmp_u64);
        med[line] = samples[line][TRIALS / 2];
        sorted_med[line] = med[line];
        if (med[line] < med[best_line]) {
            best_line = line;
        }
    }
    qsort(sorted_med, LINES, sizeof(uint64_t), cmp_u64);
    uint64_t overall_med = sorted_med[LINES / 2];

    printf("\n================ %s ================\n", label);
    for (int line = 0; line < LINES; ++line) {
        int is_hot = (med[line] * 10 < overall_med * 7); // >30% faster than median
        printf("Line %2d [idx %3d..%3d]: avg %6.1f cyc (med %4llu) %s\n",
               line, line * 8, line * 8 + 7,
               avg[line], (unsigned long long)med[line],
               is_hot ? "<-- CACHE HIT (LEAK!)" : "");
    }

    if (med[best_line] * 10 < overall_med * 7) {
        printf("\n[RESULT] LEAK DETECTED! Fastest line = %d (%llu cyc vs median %llu cyc)\n",
               best_line, (unsigned long long)med[best_line], (unsigned long long)overall_med);
        printf("[RESULT] Secret index narrowed from [0..255] -> [%d..%d] (true secret = %u)\n",
               best_line * 8, best_line * 8 + 7, (unsigned)secret_idx);
    } else {
        printf("\n[RESULT] NO LEAK: all 32 cache lines uniform (~%llu cycles, min=%llu)\n",
               (unsigned long long)overall_med, (unsigned long long)med[best_line]);
        printf("[RESULT] Attacker learns 0 bits about secret index %u.\n",
               (unsigned)secret_idx);
    }
    (void)sink;
}

int main(int argc, char **argv) {
    for (uint64_t i = 0; i < N_ELEMS; ++i) {
        TABLE[i] = i * 0x9e3779b97f4a7c15ULL;
    }

    volatile uint32_t secret_idx = (argc > 1) ? (uint32_t)atoi(argv[1]) : 173u;
    secret_idx &= 255u;

    run_attack("Normal C (tbl[secret])", c_lookup, secret_idx);
    run_attack("AEGIS    (tbl[secret])", victim_lookup, secret_idx);
    return 0;
}
