#ifndef ASTMETA_TEST_ANCHOR_H
#define ASTMETA_TEST_ANCHOR_H

#include <stdint.h>

#pragma pack(push, 1)
typedef struct {
    uint8_t skip_me;
} anchor_skip_t;

typedef struct {
    uint32_t keep_me;
} anchor_keep_t;
#pragma pack(pop)

#endif /* ASTMETA_TEST_ANCHOR_H */
