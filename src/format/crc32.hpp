#ifndef ASTMETA_FORMAT_CRC32_HPP
#define ASTMETA_FORMAT_CRC32_HPP

#include <cstddef>
#include <cstdint>

namespace astmeta {

// CRC-32/ISO-HDLC: poly 0x04C11DB7, init/xorout 0xFFFFFFFF, reflected.
// Pass the previous return value as seed to accumulate in segments.
std::uint32_t Crc32(const void* data, std::size_t size, std::uint32_t seed = 0);

}  // namespace astmeta

#endif /* ASTMETA_FORMAT_CRC32_HPP */
