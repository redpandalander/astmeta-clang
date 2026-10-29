#include <cstdio>
#include <string>

#include "astmeta/reflect.hpp"

namespace astmeta {

std::uint64_t LoadScalar(const std::byte* data, std::uint32_t byteCount) {
  std::uint64_t value = 0;
  if (kPayloadBigEndian) {
    for (std::uint32_t i = 0; i < byteCount; ++i) {
      value = (value << 8) | LoadU8(data + i);
    }
  } else {
    for (std::uint32_t i = 0; i < byteCount; ++i) {
      value |= static_cast<std::uint64_t>(LoadU8(data + i)) << (8 * i);
    }
  }
  return value;
}

void StoreScalar(std::byte* data, std::uint32_t byteCount, std::uint64_t value) {
  for (std::uint32_t i = 0; i < byteCount; ++i) {
    const std::uint32_t index = kPayloadBigEndian ? (byteCount - 1 - i) : i;
    data[index] = static_cast<std::byte>((value >> (8 * i)) & 0xFFu);
  }
}

std::uint64_t LoadBits(const std::byte* data, std::uint32_t bitOffset,
                       std::uint32_t width) {
  std::uint64_t value = 0;
  std::uint32_t got = 0;
  while (got < width) {
    const std::uint32_t absolute = bitOffset + got;
    const std::uint32_t bitInByte = absolute % 8;
    const std::uint32_t byteIndex = absolute / 8;
    const std::uint32_t take =
        (8 - bitInByte) < (width - got) ? (8 - bitInByte) : (width - got);
    const std::uint32_t mask = (1u << take) - 1u;
    const std::uint64_t slice =
        (static_cast<std::uint64_t>(LoadU8(data + byteIndex)) >> bitInByte) & mask;
    value |= slice << got;
    got += take;
  }
  return value;
}

void StoreBits(std::byte* data, std::uint32_t bitOffset, std::uint32_t width,
               std::uint64_t value) {
  std::uint32_t done = 0;
  while (done < width) {
    const std::uint32_t absolute = bitOffset + done;
    const std::uint32_t bitInByte = absolute % 8;
    const std::uint32_t byteIndex = absolute / 8;
    const std::uint32_t take =
        (8 - bitInByte) < (width - done) ? (8 - bitInByte) : (width - done);
    const std::uint32_t mask = ((1u << take) - 1u) << bitInByte;
    const std::uint8_t slice = static_cast<std::uint8_t>(
        (value >> done) & ((1ull << take) - 1ull));
    const std::uint8_t current = LoadU8(data + byteIndex);
    data[byteIndex] = static_cast<std::byte>(
        static_cast<std::uint8_t>((current & ~mask) | ((slice << bitInByte) & mask)));
    done += take;
  }
}

std::int64_t SignExtend(std::uint64_t value, std::uint32_t width) {
  if (width == 0 || width > 64) return 0;
  if (width == 64) return static_cast<std::int64_t>(value);
  const std::uint64_t sign = 1ull << (width - 1);
  return static_cast<std::int64_t>((value ^ sign) - sign);
}

FieldValue FieldValue::FromSigned(std::int64_t value) {
  FieldValue result;
  result.kind = FieldValueKind::Signed;
  result.signedValue = value;
  return result;
}

FieldValue FieldValue::FromUnsigned(std::uint64_t value) {
  FieldValue result;
  result.kind = FieldValueKind::Unsigned;
  result.unsignedValue = value;
  return result;
}

FieldValue FieldValue::FromFloat(double value) {
  FieldValue result;
  result.kind = FieldValueKind::Floating;
  result.floatValue = value;
  return result;
}

std::string FieldValue::ToString() const {
  switch (kind) {
    case FieldValueKind::Signed: return std::to_string(signedValue);
    case FieldValueKind::Unsigned: return std::to_string(unsignedValue);
    case FieldValueKind::Floating: {
      char buffer[64];
      std::snprintf(buffer, sizeof(buffer), "%.17g", floatValue);
      return buffer;
    }
    default: return "<none>";
  }
}

}  // namespace astmeta
