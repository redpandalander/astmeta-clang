#ifndef ASTMETA_REFLECT_HPP
#define ASTMETA_REFLECT_HPP

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "astmeta/model.hpp"

namespace astmeta {

inline std::uint8_t LoadU8(const std::byte* pointer) {
  return std::to_integer<std::uint8_t>(*pointer);
}

// Payload byte order is a compile-time setting; little-endian by default.
#if defined(ASTMETA_PAYLOAD_BYTE_ORDER) && (ASTMETA_PAYLOAD_BYTE_ORDER == 1)
inline constexpr bool kPayloadBigEndian = true;
#else
inline constexpr bool kPayloadBigEndian = false;
#endif

// Multi-byte scalars: assembled byte by byte in the configured order, independent of host endianness.
std::uint64_t LoadScalar(const std::byte* data, std::uint32_t byteCount);

// Bitfields: LSB-first bit stream, may cross bytes; independent of endianness.
std::uint64_t LoadBits(const std::byte* data, std::uint32_t bitOffset,
                       std::uint32_t width);

void StoreScalar(std::byte* data, std::uint32_t byteCount, std::uint64_t value);
void StoreBits(std::byte* data, std::uint32_t bitOffset, std::uint32_t width,
               std::uint64_t value);

// Sign extension; returns 0 for width 0, without undefined behavior.
std::int64_t SignExtend(std::uint64_t value, std::uint32_t width);

enum class FieldValueKind : std::uint8_t { None, Signed, Unsigned, Floating };

struct FieldValue {
  FieldValueKind kind = FieldValueKind::None;
  std::int64_t signedValue = 0;
  std::uint64_t unsignedValue = 0;
  double floatValue = 0.0;

  static FieldValue FromSigned(std::int64_t value);
  static FieldValue FromUnsigned(std::uint64_t value);
  static FieldValue FromFloat(double value);

  std::string ToString() const;
};

// Read/write a buffer by path, e.g. "hdr" / "b2.a2" / "arr[2].a1".
class Reflector {
 public:
  Reflector(const Schema& schema, std::string_view typeName);

  bool valid() const { return type_ != kInvalidType; }

  Result<FieldValue> Get(ByteRange buffer, std::string_view path) const;
  Result<void> Set(ByteRange buffer, std::string_view path,
                   const FieldValue& value) const;

  template <typename T>
  Result<T> GetAs(ByteRange buffer, std::string_view path) const {
    const Result<FieldValue> value = Get(buffer, path);
    if (!value) return value.error();
    if constexpr (std::is_floating_point<T>::value) {
      switch (value->kind) {
        case FieldValueKind::Floating: return static_cast<T>(value->floatValue);
        case FieldValueKind::Signed: return static_cast<T>(value->signedValue);
        case FieldValueKind::Unsigned:
          return static_cast<T>(value->unsignedValue);
        default: break;
      }
    } else {
      static_assert(std::is_integral<T>::value,
                    "GetAs supports only integral and floating-point types");
      switch (value->kind) {
        case FieldValueKind::Unsigned:
          return static_cast<T>(value->unsignedValue);
        case FieldValueKind::Signed: return static_cast<T>(value->signedValue);
        case FieldValueKind::Floating:
          return static_cast<T>(value->floatValue);
        default: break;
      }
    }
    return MakeError(ErrorCode::InvalidModel, "path " + std::string(path) +
                                                  " has no readable scalar value");
  }

  // Iterate direct members of this record; skips anonymous padding and nested records.
  Result<std::vector<std::pair<std::string, FieldValue>>> All(
      ByteRange buffer) const;

 private:
  struct Target {
    const Field* field = nullptr;
    TypeId type = kInvalidType;
    std::uint32_t byteOffset = 0;
    std::uint64_t bitOffset = 0;
    bool isBitfield = false;
  };

  Result<Target> Resolve(std::string_view path) const;

  const Schema& schema_;
  TypeId type_ = kInvalidType;
};

}  // namespace astmeta

#endif /* ASTMETA_REFLECT_HPP */
