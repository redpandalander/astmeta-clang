#ifndef ASTMETA_TEST_INTTYPES_SHIM_H
#define ASTMETA_TEST_INTTYPES_SHIM_H

/*
 * Compatibility shim used when analyzing the test headers: the MinGW
 * environment has no inttypes.h from the MSVC/Windows SDK, and the inttypes.h
 * bundled with clang uses #include_next to reach the system header. These test
 * structs only use fixed-width integer types, so forwarding stdint.h is enough.
 */
#include <stdint.h>

#endif /* ASTMETA_TEST_INTTYPES_SHIM_H */
