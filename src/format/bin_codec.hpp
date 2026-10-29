#ifndef ASTMETA_FORMAT_BIN_CODEC_HPP
#define ASTMETA_FORMAT_BIN_CODEC_HPP

#include <cstddef>
#include <cstdint>
#include <vector>

// bin integer encoding: fixed-width integers are big-endian, variable-length ones use LEB128 / zigzag.
namespace astmeta {
namespace bin {

inline void WriteU8(std::vector<std::uint8_t>& out, std::uint8_t value) {
  out.push_back(value);
}

inline void WriteU16BE(std::vector<std::uint8_t>& out, std::uint16_t value) {
  out.push_back(static_cast<std::uint8_t>(value >> 8));
  out.push_back(static_cast<std::uint8_t>(value));
}

inline void WriteU32BE(std::vector<std::uint8_t>& out, std::uint32_t value) {
  out.push_back(static_cast<std::uint8_t>(value >> 24));
  out.push_back(static_cast<std::uint8_t>(value >> 16));
  out.push_back(static_cast<std::uint8_t>(value >> 8));
  out.push_back(static_cast<std::uint8_t>(value));
}

inline void WriteBytes(std::vector<std::uint8_t>& out, const void* data,
                       std::size_t size) {
  const auto* bytes = static_cast<const std::uint8_t*>(data);
  out.insert(out.end(), bytes, bytes + size);
}

inline void WriteUleb(std::vector<std::uint8_t>& out, std::uint64_t value) {
  do {
    std::uint8_t byte = static_cast<std::uint8_t>(value & 0x7F);
    value >>= 7;
    if (value != 0) byte |= 0x80;
    out.push_back(byte);
  } while (value != 0);
}

// Signed: zigzag + LEB128.
inline void WriteSleb(std::vector<std::uint8_t>& out, std::int64_t value) {
  const std::uint64_t zigzag = (static_cast<std::uint64_t>(value) << 1) ^
                               static_cast<std::uint64_t>(value >> 63);
  WriteUleb(out, zigzag);
}

}  // namespace bin
}  // namespace astmeta

#endif /* ASTMETA_FORMAT_BIN_CODEC_HPP */
