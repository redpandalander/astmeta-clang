#ifndef ASTMETA_TEST_UNION_MEMBER_H
#define ASTMETA_TEST_UNION_MEMBER_H

#include <stdint.h>

/* union is not allowed as a member; an error is expected. */
#pragma pack(push, 1)
typedef struct {
    int32_t a;
} ok_t;

typedef union {
    int32_t a;
    uint8_t b;
} bad_union_t;

typedef struct {
    union {
        int32_t a;
        uint8_t b;
    } u;
} union_member_t;
#pragma pack(pop)

#endif /* ASTMETA_TEST_UNION_MEMBER_H */
