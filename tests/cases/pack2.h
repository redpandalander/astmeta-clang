#ifndef ASTMETA_TEST_PACK2_H
#define ASTMETA_TEST_PACK2_H

#include <stdint.h>

/* Only pack(1) is allowed; the text scan reports an error directly. */
#pragma pack(2)
typedef struct {
    uint8_t  a;
    uint16_t b;
} pack2_t;
#pragma pack()

#endif /* ASTMETA_TEST_PACK2_H */
