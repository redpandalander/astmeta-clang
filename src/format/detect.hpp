#ifndef ASTMETA_FORMAT_DETECT_HPP
#define ASTMETA_FORMAT_DETECT_HPP

#include <cstddef>
#include <cstdint>

namespace astmeta {

// Probe the descriptor format by content; backend Deserializer::Sniff functions reuse these.
bool SniffBin(const std::uint8_t* head, std::size_t size);
bool SniffJson(const std::uint8_t* head, std::size_t size);
bool SniffCsv(const std::uint8_t* head, std::size_t size);
bool SniffCHeader(const std::uint8_t* head, std::size_t size);

}  // namespace astmeta

#endif /* ASTMETA_FORMAT_DETECT_HPP */
