#ifndef ASTMETA_FORMATS_BIN_HPP
#define ASTMETA_FORMATS_BIN_HPP

#include <cstdint>
#include <memory>

namespace astmeta {

class ISerializer;
class IDeserializer;

// bin format constants: magic, version, header size, and extension.
inline constexpr std::uint32_t kBinMagic = 0x4153544Du;  // "ASTM"
inline constexpr std::uint8_t kBinVersionMajor = 0;
inline constexpr std::uint8_t kBinVersionMinor = 1;
inline constexpr std::uint32_t kBinHeaderSize = 32;
inline constexpr char kBinExtension[] = ".bin";

std::unique_ptr<ISerializer> MakeBinWriter();
std::unique_ptr<IDeserializer> MakeBinReader();

}  // namespace astmeta

#endif /* ASTMETA_FORMATS_BIN_HPP */
