#ifndef ASTMETA_TEST_INCOMPLETE_H
#define ASTMETA_TEST_INCOMPLETE_H

#include <stdint.h>

/* An incomplete type must not be used by value; an error is expected. */
struct opaque_type;

#pragma pack(push, 1)
typedef struct {
    struct opaque_type value;
} incomplete_t;
#pragma pack(pop)

#endif /* ASTMETA_TEST_INCOMPLETE_H */
