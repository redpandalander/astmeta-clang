#ifndef ASTMETA_FORMAT_IO_INTERNAL_HPP
#define ASTMETA_FORMAT_IO_INTERNAL_HPP

#include <cstddef>
#include <cstdint>
#include <vector>

#include "astmeta/format.hpp"

namespace astmeta {

// Read the whole ByteSource into memory; shared by all readers.
inline bool ReadAll(ByteSource& source, std::vector<std::uint8_t>* out) {
  std::uint8_t buffer[4096];
  for (;;) {
    const std::size_t count = source.Read(buffer, sizeof(buffer));
    if (count == 0) break;
    out->insert(out->end(), buffer, buffer + count);
    if (count < sizeof(buffer) && source.eof()) break;
  }
  return true;
}

}  // namespace astmeta

#endif /* ASTMETA_FORMAT_IO_INTERNAL_HPP */
