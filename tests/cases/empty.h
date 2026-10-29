#ifndef ASTMETA_TEST_EMPTY_H
#define ASTMETA_TEST_EMPTY_H

/* An empty struct only produces a Warning and does not block output by
 * default; --Werror upgrades it to exit code 3. */
#pragma pack(push, 1)
typedef struct {
} empty_t;
#pragma pack(pop)

#endif /* ASTMETA_TEST_EMPTY_H */
