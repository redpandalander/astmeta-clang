#ifndef ASTMETA_TEST_LONG_TYPES_H
#define ASTMETA_TEST_LONG_TYPES_H

/* On the Windows LLP64 target, long is 4 bytes and long long is 8 bytes. */
#pragma pack(push, 1)
typedef struct {
    long          id;
    unsigned long count;
    long long     big;
} long_types_t;
#pragma pack(pop)

#endif /* ASTMETA_TEST_LONG_TYPES_H */
