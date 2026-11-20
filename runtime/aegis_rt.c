#include "aegis_rt.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Errors
static void rt_fail(const char* fmt, ...){
    va_list ap;
    va_start(ap, fmt);
    fputs("aegis runtime: ", stderr);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
    fflush(stdout);
    exit(1);
}

// Output
static bool g_line_started = false;

static void begin_item(void){
    if (g_line_started){
        putchar(' ');
    }
    g_line_started = true;
}

void aegis_print_end(void){
    putchar('\n');
    fflush(stdout);
    g_line_started = false;
}

static void put_dec(aegis_u128 v){
    char buf[40];
    int i = 0;
    do {
        buf[i++] = (char)('0' + (int)(v % 10));
        v /= 10;
    } while (v != 0);
    while (i > 0){
        putchar(buf[--i]);
    }
}

static void put_hex(aegis_u128 v, int bytes){
    static const char digits[] = "0123456789abcdef";
    for (int i = 2 * bytes - 1; i >= 0; --i){
        putchar(digits[(int)((v >> (4 * i)) & 0xF)]);
    }
}

static void put_value(aegis_u128 v, bool is_bool){
    if (is_bool){
        fputs(v ? "true" : "false", stdout);
    }
    else{
        put_dec(v);
    }
}

// Input
static void next_token(char* buf, size_t cap, const char* what){
    int c;
    do {
        c = getchar();
    } while (c != EOF && isspace(c));
    if (c == EOF){
        rt_fail("%s: unexpected end of input", what);
    }
    size_t n = 0;
    while (c != EOF && !isspace(c)){
        if (n + 1 >= cap){
            rt_fail("%s: input token too long", what);
        }
        buf[n++] = (char)c;
        c = getchar();
    }
    buf[n] = '\0';
}

static int hex_value(int c){
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static aegis_u128 parse_number(const char* s, aegis_u128 max, const char* what){
    aegis_u128 v = 0;
    const bool hex = (s[0] == '0' && (s[1] == 'x' || s[1] == 'X'));
    const char* p = hex ? s + 2 : s;
    const unsigned base = hex ? 16 : 10;
    if (*p == '\0'){
        rt_fail("%s: invalid number '%s'", what, s);
    }
    for (; *p; ++p){
        const int d = hex ? hex_value((unsigned char)*p) : (isdigit((unsigned char)*p) ? *p - '0' : -1);
        if (d < 0){
            rt_fail("%s: invalid number '%s'", what, s);
        }
        if (v > (max - (aegis_u128)d) / base){
            rt_fail("%s: value '%s' is out of range", what, s);
        }
        v = v * base + (aegis_u128)d;
    }
    return v;
}

static aegis_u128 read_scalar(aegis_u128 max, bool is_bool, const char* what){
    char tok[128];
    next_token(tok, sizeof tok, what);
    if (is_bool){
        if (strcmp(tok, "true") == 0 || strcmp(tok, "1") == 0) return 1;
        if (strcmp(tok, "false") == 0 || strcmp(tok, "0") == 0) return 0;
        rt_fail("%s: expected true/false/1/0 but found '%s'", what, tok);
    }
    return parse_number(tok, max, what);
}

static aegis_u128 read_hex_scalar(int bytes, aegis_u128 max, const char* what){
    char tok[128];
    next_token(tok, sizeof tok, what);
    const char* p = (tok[0] == '0' && (tok[1] == 'x' || tok[1] == 'X')) ? tok + 2 : tok;
    const size_t len = strlen(p);
    if (len == 0 || len > (size_t)(2 * bytes)){
        rt_fail("%s: expected 1 to %d hex digits but found '%s'", what, 2 * bytes, tok);
    }
    aegis_u128 v = 0;
    for (; *p; ++p){
        const int d = hex_value((unsigned char)*p);
        if (d < 0){
            rt_fail("%s: invalid hex digit in '%s'", what, tok);
        }
        v = (v << 4) | (aegis_u128)d;
    }
    if (v > max){
        rt_fail("%s: value '%s' is out of range", what, tok);
    }
    return v;
}

static aegis_u128 read_hex_digits(int bytes, const char* what){
    aegis_u128 v = 0;
    for (int i = 0; i < 2 * bytes; ++i){
        int c;
        do {
            c = getchar();
        } while (c != EOF && isspace(c));
        if (c == EOF){
            rt_fail("%s: unexpected end of input", what);
        }
        const int d = hex_value(c);
        if (d < 0){
            rt_fail("%s: invalid hex digit '%c'", what, c);
        }
        v = (v << 4) | (aegis_u128)d;
    }
    return v;
}

// Per type
#define AEGIS_RT_DEFINE(T, CT, BYTES, MAX, IS_BOOL)                                   \
    void aegis_print_##T(CT v){                                                       \
        begin_item();                                                                 \
        put_value((aegis_u128)v, IS_BOOL);                                            \
    }                                                                                 \
    void aegis_print_hex_##T(CT v){                                                   \
        begin_item();                                                                 \
        put_hex((aegis_u128)v, BYTES);                                                \
    }                                                                                 \
    void aegis_print_##T##_array(const CT* a, uint64_t n){                            \
        begin_item();                                                                 \
        putchar('[');                                                                 \
        for (uint64_t i = 0; i < n; ++i){                                             \
            if (i) fputs(", ", stdout);                                               \
            put_value((aegis_u128)a[i], IS_BOOL);                                     \
        }                                                                             \
        putchar(']');                                                                 \
    }                                                                                 \
    void aegis_print_hex_##T##_array(const CT* a, uint64_t n){                        \
        begin_item();                                                                 \
        for (uint64_t i = 0; i < n; ++i){                                             \
            put_hex((aegis_u128)a[i], BYTES);                                         \
        }                                                                             \
    }                                                                                 \
    void aegis_read_##T(CT* p){                                                       \
        *p = (CT)read_scalar(MAX, IS_BOOL, "read(" #T ")");                           \
    }                                                                                 \
    void aegis_read_hex_##T(CT* p){                                                   \
        *p = (CT)read_hex_scalar(BYTES, MAX, "read_hex(" #T ")");                     \
    }                                                                                 \
    void aegis_read_hex_##T##_array(CT* a, uint64_t n){                               \
        for (uint64_t i = 0; i < n; ++i){                                             \
            const aegis_u128 v = read_hex_digits(BYTES, "read_hex(" #T "[])");         \
            if (v > (MAX)){                                                           \
                rt_fail("read_hex(" #T "[]): element %llu is out of range",           \
                        (unsigned long long)i);                                       \
            }                                                                         \
            a[i] = (CT)v;                                                             \
        }                                                                             \
    }

AEGIS_RT_DEFINE(bool, bool, 1, (aegis_u128)1, true)
AEGIS_RT_DEFINE(u8, uint8_t, 1, (aegis_u128)UINT8_MAX, false)
AEGIS_RT_DEFINE(u16, uint16_t, 2, (aegis_u128)UINT16_MAX, false)
AEGIS_RT_DEFINE(u32, uint32_t, 4, (aegis_u128)UINT32_MAX, false)
AEGIS_RT_DEFINE(u64, uint64_t, 8, (aegis_u128)UINT64_MAX, false)
AEGIS_RT_DEFINE(u128, aegis_u128, 16, ~(aegis_u128)0, false)
