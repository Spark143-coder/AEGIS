#ifndef AEGIS_RT_H
#define AEGIS_RT_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef unsigned __int128 aegis_u128;

#define AEGIS_RT_DECLARE(T, CT)                                         \
    void aegis_print_##T(CT v);                                         \
    void aegis_print_hex_##T(CT v);                                     \
    void aegis_print_##T##_array(const CT* a, uint64_t n);              \
    void aegis_print_hex_##T##_array(const CT* a, uint64_t n);          \
    void aegis_read_##T(CT* p);                                         \
    void aegis_read_hex_##T(CT* p);                                     \
    void aegis_read_hex_##T##_array(CT* a, uint64_t n);

AEGIS_RT_DECLARE(bool, bool)
AEGIS_RT_DECLARE(u8, uint8_t)
AEGIS_RT_DECLARE(u16, uint16_t)
AEGIS_RT_DECLARE(u32, uint32_t)
AEGIS_RT_DECLARE(u64, uint64_t)
AEGIS_RT_DECLARE(u128, aegis_u128)

#undef AEGIS_RT_DECLARE

void aegis_print_end(void);

#ifdef __cplusplus
}
#endif

#endif
