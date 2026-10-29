#ifndef ASTMETA_TEST_SAMPLE_H
#define ASTMETA_TEST_SAMPLE_H

#include <stdint.h>

#pragma pack(push, 1)
typedef struct {
    int32_t  a;
    int8_t   s[3];
    uint16_t arr[4];
    uint32_t bf1 : 1;
    uint32_t bf2 : 7;
    uint32_t bf3 : 5;
    uint32_t :19;
    uint8_t  u8;
} sample_base_t;

typedef struct {
    int32_t       hdr;
    sample_base_t nested;
    sample_base_t nest_arr[2];
    double        d;
} sample_outer_t;
#pragma pack(pop)

#endif /* ASTMETA_TEST_SAMPLE_H */
