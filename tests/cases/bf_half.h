#ifndef ASTMETA_TEST_BF_HALF_H
#define ASTMETA_TEST_BF_HALF_H

#include <stdint.h>

/* A 12-bit bitfield span is not a multiple of 32; an error is expected. */
#pragma pack(push, 1)
typedef struct {
    uint32_t a : 12;
} bf_half_t;
#pragma pack(pop)

#endif /* ASTMETA_TEST_BF_HALF_H */
