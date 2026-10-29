#ifndef ASTMETA_TEST_BF_ZERO_H
#define ASTMETA_TEST_BF_ZERO_H

#include <stdint.h>

/* Zero-width bitfields are rejected; an error is expected. */
#pragma pack(push, 1)
typedef struct {
    uint8_t a : 4;
    uint8_t : 0;
    uint8_t b : 4;
} bf_zero_t;
#pragma pack(pop)

#endif /* ASTMETA_TEST_BF_ZERO_H */
