#include <algorithm>
#include <cstring>

#include "astmeta/format.hpp"

namespace astmeta {

std::size_t MemorySource::Read(void* data, std::size_t size) {
  const std::size_t available = size_ - offset_;
  const std::size_t count = std::min(size, available);
  if (count != 0) {
    std::memcpy(data, data_ + offset_, count);
    offset_ += count;
  }
  return count;
}

}  // namespace astmeta
