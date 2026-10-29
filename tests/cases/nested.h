#ifndef ASTMETA_TEST_NESTED_H
#define ASTMETA_TEST_NESTED_H

#include <stdint.h>

#pragma pack(push, 1)
typedef struct {
    uint16_t x;
    int8_t   y;
} inner_t;

typedef struct {
    int32_t hdr;
    inner_t children[3];
} nested_t;
#pragma pack(pop)

#endif /* ASTMETA_TEST_NESTED_H */
