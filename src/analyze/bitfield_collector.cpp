#include "bitfield_collector.hpp"

#include <cstdint>
#include <string>
#include <vector>

#include "clang_util.hpp"

namespace astmeta {

Result<BitfieldInfo> CollectBitfield(CXCursor field) {
  if (clang_Cursor_isBitField(field) == 0) {
    return ErrorAt(field, ErrorCode::InvalidSchema,
                   "member is not declared as a bit-field");
  }
  const int width = clang_getFieldDeclBitWidth(field);
  if (width <= 0) {
    return ErrorAt(field, ErrorCode::InvalidSchema,
                   "bit-field width must be >= 1 (zero-width bit-field T :0 is forbidden)");
  }
  const long long offset = clang_Cursor_getOffsetOfField(field);
  if (offset < 0) {
    return ErrorAt(field, ErrorCode::InvalidSchema,
                   "cannot get bit-field offset (declaration is incomplete)");
  }
  BitfieldInfo info;
  info.bitOffset = static_cast<std::uint32_t>(offset);
  info.bitWidth = static_cast<std::uint16_t>(width);
  return info;
}

Result<std::uint32_t> CollectByteOffset(CXCursor field) {
  const long long bits = clang_Cursor_getOffsetOfField(field);
  if (bits < 0) {
    return ErrorAt(field, ErrorCode::InvalidSchema,
                   "cannot get field offset (type is incomplete)");
  }
  if (bits % 8 != 0) {
    return ErrorAt(field, ErrorCode::InvalidSchema,
                   "non-bit-field offset is not byte aligned (bit " + std::to_string(bits) +
                       ")");
  }
  return static_cast<std::uint32_t>(bits / 8);
}

Result<std::vector<std::uint32_t>> CollectArrayDims(CXType type,
                                                    CXCursor field) {
  std::vector<std::uint32_t> dims;
  CXType current = type;
  for (int depth = 0; depth < 16; ++depth) {
    if (current.kind == CXType_Elaborated) {
      current = clang_getCanonicalType(current);
      continue;
    }
    if (current.kind == CXType_IncompleteArray) {
      return ErrorAt(field, ErrorCode::InvalidSchema,
                     "flexible array (T x[]) is not allowed as a member; use a fixed-size array");
    }
    if (current.kind == CXType_VariableArray) {
      return ErrorAt(field, ErrorCode::InvalidSchema,
                     "variable-length array (VLA) is not allowed as a member; use a fixed-size array");
    }
    if (current.kind != CXType_ConstantArray) break;
    const long long length = clang_getArraySize(current);
    if (length < 0) {
      return ErrorAt(field, ErrorCode::InvalidSchema,
                     "array length cannot be determined; use a fixed-size array");
    }
    // Zero-length array (T x[0]) is a common flexible tail; keep dims=[0] and let validate restrict its position.
    dims.push_back(static_cast<std::uint32_t>(length));
    current = clang_getArrayElementType(current);
  }
  return dims;
}

bool HasEmptyName(CXCursor field) { return CursorSpelling(field).empty(); }

}  // namespace astmeta
