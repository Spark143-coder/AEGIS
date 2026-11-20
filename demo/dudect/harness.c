/* dudect harness for AES-128: times aes128_encrypt_block() from whichever implementation it is
 * linked with (aes.c built with -DNO_MAIN, or aes.aegis without its main). Built and run by run.sh.
 *
 *     ./dudect_x <plaintext|key> [seconds=30]
 *
 *   plaintext|key  which input is secret; the other input is random but fixed for the whole run
 *   seconds        time budget; stops early if a leak is found
 *
 * Exit status: 1 if dudect found a leak (max |t| > 10), 0 otherwise.
 * Needs the official dudect.h (https://github.com/oreparaz/dudect) on the include path. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#define DUDECT_IMPLEMENTATION
#include "dudect.h"

void aes128_encrypt_block(uint8_t* plaintext, uint8_t* round_keys, uint8_t* ciphertext);

static int key_mode;               /* 0: the plaintext is secret, 1: the round keys are secret */
static uint8_t other_pt[16];       /* the non-secret input, fixed for the whole run */
static uint8_t other_keys[176];

uint8_t do_one_computation(uint8_t* data){
    uint8_t ct[16];
    if (key_mode) aes128_encrypt_block(other_pt, data, ct);
    else          aes128_encrypt_block(data, other_keys, ct);
    return ct[0];   /* use the output so the call is not optimized away */
}

/* Class 0 = fixed input (all zeros), class 1 = random input. Every chunk is written once, in
 * order: dudect's examples memset the class-0 chunks after filling the buffer with random bytes,
 * which leaves class-0 data more recently written, so more often in cache, and that alone can
 * push |t| over 10 for a fast constant-time function when the buffer is bigger than L2. */
void prepare_inputs(dudect_config_t* c, uint8_t* input, uint8_t* classes){
    static uint8_t* pool;
    static size_t pool_size;
    const size_t total = c->number_measurements * c->chunk_size;
    if (pool_size < total){
        free(pool);
        if (!(pool = malloc(total))){ fprintf(stderr, "out of memory\n"); exit(2); }
        pool_size = total;
    }
    randombytes(pool, total);
    for (size_t i = 0; i < c->number_measurements; i++){
        uint8_t* chunk = input + i * c->chunk_size;
        classes[i] = randombit();
        if (classes[i]) memcpy(chunk, pool + i * c->chunk_size, c->chunk_size);
        else            memset(chunk, 0, c->chunk_size);
    }
}

int main(int argc, char** argv){
    key_mode = argc > 1 && strcmp(argv[1], "key") == 0;
    const double budget = argc > 2 ? atof(argv[2]) : 30.0;
    randombytes(other_pt, sizeof other_pt);
    randombytes(other_keys, sizeof other_keys);

    dudect_config_t config = { .chunk_size = key_mode ? 176 : 16, .number_measurements = 20000 };
    dudect_ctx_t ctx;
    dudect_init(&ctx, &config);
    struct timespec start, now;
    clock_gettime(CLOCK_MONOTONIC, &start);
    dudect_state_t state;
    do {
        state = dudect_main(&ctx);   /* one batch; prints a "meas: ..." status line */
        clock_gettime(CLOCK_MONOTONIC, &now);
    } while (state == DUDECT_NO_LEAKAGE_EVIDENCE_YET
             && (now.tv_sec - start.tv_sec) + 1e-9 * (now.tv_nsec - start.tv_nsec) < budget);
    dudect_free(&ctx);
    return state == DUDECT_LEAKAGE_FOUND ? 1 : 0;
}
