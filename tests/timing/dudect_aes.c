#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <x86intrin.h>

// External function from AEGIS compiled module
extern void aes128_encrypt_block(const uint8_t *plaintext, const uint8_t *expanded_keys, uint8_t *ciphertext);

// Dudect online statistical accumulator (Welford's algorithm)
typedef struct {
    double count;
    double mean;
    double m2;
} t_context_t;

static void t_init(t_context_t *ctx) {
    ctx->count = 0.0;
    ctx->mean = 0.0;
    ctx->m2 = 0.0;
}

static void t_push(t_context_t *ctx, double x) {
    ctx->count += 1.0;
    double delta = x - ctx->mean;
    ctx->mean += delta / ctx->count;
    double delta2 = x - ctx->mean;
    ctx->m2 += delta * delta2;
}

static double t_variance(const t_context_t *ctx) {
    if (ctx->count < 2.0) return 0.0;
    return ctx->m2 / (ctx->count - 1.0);
}

static double t_compute(const t_context_t *ctx0, const t_context_t *ctx1) {
    double var0 = t_variance(ctx0);
    double var1 = t_variance(ctx1);
    double num = ctx0->mean - ctx1->mean;
    double den = sqrt((var0 / ctx0->count) + (var1 / ctx1->count));
    if (den == 0.0) return 0.0;
    return num / den;
}

// Simple xorshift128+ PRNG
static uint64_t rng_state[2] = {0x123456789ULL, 0x987654321ULL};
static inline uint64_t xorshift128plus(void) {
    uint64_t s1 = rng_state[0];
    const uint64_t s0 = rng_state[1];
    rng_state[0] = s0;
    s1 ^= s1 << 23;
    rng_state[1] = s1 ^ s0 ^ (s1 >> 18) ^ (s0 >> 5);
    return rng_state[1] + s0;
}

static inline void random_bytes(uint8_t *buf, size_t n) {
    for (size_t i = 0; i < n; i += 8) {
        uint64_t r = xorshift128plus();
        size_t chunk = (n - i < 8) ? (n - i) : 8;
        memcpy(buf + i, &r, chunk);
    }
}

// Accurate cycle counter
static inline uint64_t cpucycles(void) {
    unsigned int aux;
    return __rdtscp(&aux);
}

#define NUM_MEASUREMENTS 100000

int main(void) {
    printf("===================================================\n");
    printf("   DUDECT CONSTANT TIME EVALUATION FOR AEGIS AES   \n");
    printf("===================================================\n");
    printf("Total iterations : %d\n", NUM_MEASUREMENTS);
    printf("Passing criteria : |t| < 4.5 (Welch two sample t-test)\n\n");

    uint8_t fixed_key[176];
    uint8_t fixed_pt[16];
    random_bytes(fixed_key, sizeof(fixed_key));
    random_bytes(fixed_pt, sizeof(fixed_pt));

    uint8_t pt[16];
    uint8_t ct[16];

    // Warm up
    for (int i = 0; i < 1000; ++i) {
        aes128_encrypt_block(fixed_pt, fixed_key, ct);
    }

    // Allocate buffer for measurements to filter out OS interrupt spikes
    uint64_t *cycles = (uint64_t *)malloc(NUM_MEASUREMENTS * sizeof(uint64_t));
    uint8_t *classes = (uint8_t *)malloc(NUM_MEASUREMENTS * sizeof(uint8_t));
    if (!cycles || !classes) {
        fprintf(stderr, "Out of memory\n");
        return 1;
    }

    // Collect measurements
    for (int i = 0; i < NUM_MEASUREMENTS; ++i) {
        uint8_t cls = (uint8_t)(xorshift128plus() & 1);
        classes[i] = cls;

        if (cls == 0) {
            memcpy(pt, fixed_pt, sizeof(pt));
        } else {
            random_bytes(pt, sizeof(pt));
        }

        uint64_t t0 = cpucycles();
        aes128_encrypt_block(pt, fixed_key, ct);
        uint64_t t1 = cpucycles();

        cycles[i] = (t1 > t0) ? (t1 - t0) : 0;
    }

    // Find median/average cycle count to determine dynamic outlier cutoff
    double sum = 0.0;
    for (int i = 0; i < 1000; ++i) {
        sum += (double)cycles[i];
    }
    double approx_mean = sum / 1000.0;
    // Outliers are measurements > 3x the average (OS interrupts / context switches)
    uint64_t CUTOFF = (uint64_t)(approx_mean * 3.0);
    int discarded = 0;

    // Welford accumulators
    t_context_t ctx0, ctx1;
    t_init(&ctx0);
    t_init(&ctx1);

    for (int i = 0; i < NUM_MEASUREMENTS; ++i) {
        if (cycles[i] > CUTOFF || cycles[i] == 0) {
            discarded++;
            continue;
        }
        if (classes[i] == 0) {
            t_push(&ctx0, (double)cycles[i]);
        } else {
            t_push(&ctx1, (double)cycles[i]);
        }
    }

    double t_val = t_compute(&ctx0, &ctx1);
    double abs_t = fabs(t_val);

    printf("Results:\n");
    printf("  Samples Class 0 (Fixed)  : %.0f (mean: %.2f cycles)\n", ctx0.count, ctx0.mean);
    printf("  Samples Class 1 (Random) : %.0f (mean: %.2f cycles)\n", ctx1.count, ctx1.mean);
    printf("  Discarded Outliers       : %d\n", discarded);
    printf("  Difference in Means      : %.4f cycles\n", ctx0.mean - ctx1.mean);
    printf("  Welch t-statistic        : %.4f\n", t_val);
    printf("  |t|                      : %.4f\n\n", abs_t);

    if (abs_t < 4.5) {
        printf("VERDICT: PASS (|t| < 4.5). Constant time execution statistically confirmed!\n");
    } else {
        printf("VERDICT: FAIL (|t| >= 4.5). Timing side channel detected!\n");
    }
    printf("===================================================\n");

    free(cycles);
    free(classes);
    return (abs_t < 4.5) ? 0 : 1;
}
