#ifndef ASTMETA_TEST_BITFIELD_H
#define ASTMETA_TEST_BITFIELD_H

#include <stdint.h>

#pragma pack(push, 1)
typedef struct {
    uint8_t  a : 1;
    uint8_t  b : 7;
    uint16_t c : 5;
    uint16_t :11;
    uint16_t d : 16;
} bitfield_t;
#pragma pack(pop)

#endif /* ASTMETA_TEST_BITFIELD_H */
