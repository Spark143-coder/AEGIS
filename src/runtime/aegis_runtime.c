#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

static void print_u128_dec(unsigned __int128 v) {
    if (v == 0) { putchar('0'); return; }
    char buf[40];
    int n = 0;
    while (v > 0) { buf[n++] = (char)('0' + (v % 10)); v /= 10; }
    while (n > 0) putchar(buf[--n]);
}

static void print_u128_hex(unsigned __int128 v) {
    uint64_t hi = (uint64_t)(v >> 64);
    uint64_t lo = (uint64_t)v;
    if (hi) printf("0x%" PRIx64 "%016" PRIx64, hi, lo);
    else    printf("0x%" PRIx64, lo);
}

void aegis_read_i1(bool* out)     { unsigned x = 0; if (scanf("%u", &x) == 1) *out = (x != 0); }
void aegis_read_i8(uint8_t* out)  { unsigned x = 0; if (scanf("%u", &x) == 1) *out = (uint8_t)x; }
void aegis_read_i16(uint16_t* out){ unsigned x = 0; if (scanf("%u", &x) == 1) *out = (uint16_t)x; }
void aegis_read_i32(uint32_t* out){ (void)scanf("%" SCNu32, out); }
void aegis_read_i64(uint64_t* out){ (void)scanf("%" SCNu64, out); }
void aegis_read_i128(unsigned __int128* out) {
    char s[64];
    if (scanf("%63s", s) != 1) return;
    unsigned __int128 v = 0;
    for (int i = 0; s[i] >= '0' && s[i] <= '9'; ++i) v = v * 10 + (unsigned)(s[i] - '0');
    *out = v;
}

void aegis_read_hex(uint8_t* buf, int64_t len) {
    for (int64_t i = 0; i < len; ++i) {
        unsigned byte = 0;
        if (scanf(" %2x", &byte) != 1) break;
        buf[i] = (uint8_t)byte;
    }
}

void aegis_print_i1(bool v)             { printf("%s ", v ? "true" : "false"); }
void aegis_print_i8(uint8_t v)          { printf("%" PRIu8 " ", v); }
void aegis_print_i16(uint16_t v)        { printf("%" PRIu16 " ", v); }
void aegis_print_i32(uint32_t v)        { printf("%" PRIu32 " ", v); }
void aegis_print_i64(uint64_t v)        { printf("%" PRIu64 " ", v); }
void aegis_print_i128(unsigned __int128 v) { print_u128_dec(v); putchar(' '); }

void aegis_print_hex_i1(bool v)             { printf("0x%x ", v ? 1 : 0); }
void aegis_print_hex_i8(uint8_t v)          { printf("%02" PRIx8 " ", v); }
void aegis_print_hex_i16(uint16_t v)        { printf("%04" PRIx16 " ", v); }
void aegis_print_hex_i32(uint32_t v)        { printf("%08" PRIx32 " ", v); }
void aegis_print_hex_i64(uint64_t v)        { printf("%016" PRIx64 " ", v); }
void aegis_print_hex_i128(unsigned __int128 v) { print_u128_hex(v); putchar(' '); }

void aegis_print_hex_bytes(const uint8_t* buf, int64_t len) {
    for (int64_t i = 0; i < len; ++i) printf("%02" PRIx8, buf[i]);
}

void aegis_print_arr_i8(const uint8_t* a, int64_t n)  { for (int64_t i = 0; i < n; ++i) printf("%" PRIu8 " ", a[i]); }
void aegis_print_arr_i16(const uint16_t* a, int64_t n){ for (int64_t i = 0; i < n; ++i) printf("%" PRIu16 " ", a[i]); }
void aegis_print_arr_i32(const uint32_t* a, int64_t n){ for (int64_t i = 0; i < n; ++i) printf("%" PRIu32 " ", a[i]); }
void aegis_print_arr_i64(const uint64_t* a, int64_t n){ for (int64_t i = 0; i < n; ++i) printf("%" PRIu64 " ", a[i]); }
void aegis_print_arr_i128(const unsigned __int128* a, int64_t n) {
    for (int64_t i = 0; i < n; ++i) { print_u128_dec(a[i]); putchar(' '); }
}

void aegis_print_nl(void) { putchar('\n'); }
