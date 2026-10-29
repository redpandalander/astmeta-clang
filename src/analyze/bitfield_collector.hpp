#ifndef ASTMETA_ANALYZE_BITFIELD_COLLECTOR_HPP
#define ASTMETA_ANALYZE_BITFIELD_COLLECTOR_HPP

#include <clang-c/Index.h>

#include <cstdint>
#include <vector>

#include "astmeta/result.hpp"

namespace astmeta {

struct BitfieldInfo {
  std::uint32_t bitOffset = 0;
  std::uint16_t bitWidth = 0;
};

// Bit-field collection: offsets are in bits, widths come from clang;
// Zero-width bit-fields (T :0) are not supported.
Result<BitfieldInfo> CollectBitfield(CXCursor field);

// Byte offset of a plain field (clang returns bits; divide by 8).
Result<std::uint32_t> CollectByteOffset(CXCursor field);

// Expands the dimensions of a constant array.
// Flexible arrays (T x[]) and variable-length arrays (VLA) are not supported.
Result<std::vector<std::uint32_t>> CollectArrayDims(CXType type, CXCursor field);

// Anonymous padding bit-fields have an empty spelling.
bool HasEmptyName(CXCursor field);

}  // namespace astmeta

#endif /* ASTMETA_ANALYZE_BITFIELD_COLLECTOR_HPP */
