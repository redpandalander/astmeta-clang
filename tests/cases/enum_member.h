#ifndef ASTMETA_TEST_ENUM_MEMBER_H
#define ASTMETA_TEST_ENUM_MEMBER_H

#include <stdint.h>

/* enum is not allowed as a member; an error is expected. */
#pragma pack(push, 1)
typedef enum {
    ASTMETA_MODE_A = 1,
    ASTMETA_MODE_B = 2
} mode_t;

typedef struct {
    mode_t mode;
} enum_member_t;
#pragma pack(pop)

#endif /* ASTMETA_TEST_ENUM_MEMBER_H */
