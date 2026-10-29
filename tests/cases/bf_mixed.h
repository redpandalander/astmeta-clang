#ifndef ASTMETA_TEST_BF_MIXED_H
#define ASTMETA_TEST_BF_MIXED_H

#include <stdint.h>

/* Mixing base types in one contiguous bitfield span; an error is expected. */
#pragma pack(push, 1)
typedef struct {
    uint8_t  a : 4;
    uint32_t b : 4;
} bf_mixed_t;
#pragma pack(pop)

#endif /* ASTMETA_TEST_BF_MIXED_H */
