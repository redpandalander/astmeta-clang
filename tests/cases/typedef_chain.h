#ifndef ASTMETA_TEST_TYPEDEF_CHAIN_H
#define ASTMETA_TEST_TYPEDEF_CHAIN_H

#include <stdint.h>

#pragma pack(push, 1)
typedef uint32_t u32_alias;
typedef u32_alias u32_alias2;

typedef struct {
    u32_alias2 v;
} typedef_chain_t;
#pragma pack(pop)

#endif /* ASTMETA_TEST_TYPEDEF_CHAIN_H */
