/*
 * VICTIM (C) - a standalone login program with an insecure password check.
 *
 * Run it directly:
 *     clang -O2 password_check.c -o password_check
 *     ./password_check 'AEGIS lwk da best!'   ->  Password correct
 *     ./password_check hunter2               ->  Password incorrect
 *
 * The check (byte_strcmp) compares the guess with the stored secret one byte at
 * a time and RETURNS AT THE FIRST MISMATCH, so a guess that gets more leading
 * bytes right runs longer. That timing difference is what attacker.c exploits
 * to recover the password without ever reading it. See password.aegis for the
 * constant-time version, and the comment in attacker.c for why this leaks and
 * what mcu_byte_cost() models.
 *
 * This file is BOTH the standalone program (its main, below) and the victim
 * object the attacker links against. Building with -DAEGIS_ATTACK drops main()
 * so attacker.c can provide its own and call check_password() directly.
 */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>

#define PIN_LEN 18

/* The hidden password: "AEGIS lwk da best!" */
static const uint8_t PIN[PIN_LEN] = {
    'A','E','G','I','S',' ','l','w','k',' ','d','a',' ','b','e','s','t','!'
};

/* The per-character cost the embedded CPU really spends handling one byte
 * (bus read, compare, housekeeping). It makes the per-byte timing difference
 * measurable; it does not cause the leak - the early return does. volatile
 * stops the optimizer removing it. (See attacker.c for the full explanation.) */
static void mcu_byte_cost(uint8_t c)
{
    volatile uint32_t t = c;
    for (int k = 0; k < 400; k++)
        t = t * 1664525u + 1013904223u;
    (void)t;
}

/* Embedded-style strcmp: byte by byte, early exit on the first mismatch. */
static int byte_strcmp(const uint8_t *a, const uint8_t *b, int n)
{
    for (int i = 0; i < n; i++) {
        mcu_byte_cost(a[i]);        /* real per-byte cost on the device */
        if (a[i] != b[i])
            return a[i] - b[i];     /* EARLY EXIT: time depends on the secret */
    }
    return 0;
}

/* Returns true iff guess equals the stored password. Linked by attacker.c. */
bool check_password(const uint8_t guess[PIN_LEN])
{
    return byte_strcmp(guess, PIN, PIN_LEN) == 0;
}

#ifndef AEGIS_ATTACK
int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: %s <password>\n", argv[0]);
        return 2;
    }

    /* Copy the typed password into a fixed 8-byte buffer (pad short, clip long). */
    uint8_t guess[PIN_LEN] = {0};
    size_t n = strlen(argv[1]);
    if (n > PIN_LEN) n = PIN_LEN;
    memcpy(guess, argv[1], n);

    if (check_password(guess)) {
        printf("Password correct\n");
        return 0;
    } else {
        printf("Password incorrect\n");
        return 1;
    }
}
#endif
