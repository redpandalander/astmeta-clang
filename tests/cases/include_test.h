#ifndef ASTMETA_TEST_INCLUDE_H
#define ASTMETA_TEST_INCLUDE_H

#include <stdint.h>

#include "inc/child.h"

#pragma pack(push, 1)
typedef struct {
    child_t child;
    uint8_t tail;
} include_test_t;
#pragma pack(pop)

#endif /* ASTMETA_TEST_INCLUDE_H */
