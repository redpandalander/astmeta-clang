#include <cerrno>
#include <cstring>

#include "astmeta/format.hpp"

namespace astmeta {

void VectorSink::Write(const void* data, std::size_t size) {
  const auto* bytes = static_cast<const std::uint8_t*>(data);
  data_.insert(data_.end(), bytes, bytes + size);
}

std::vector<std::uint8_t> VectorSink::Take() { return std::move(data_); }

FileSink::FileSink(const std::filesystem::path& path) {
  errno = 0;
  stream_.open(path, std::ios::binary | std::ios::trunc);
  ok_ = stream_.is_open();
  if (!ok_) {
    error_ = errno != 0 ? std::strerror(errno) : "failed to open ofstream";
  }
}

FileSink::~FileSink() {
  if (stream_.is_open()) stream_.flush();
}

void FileSink::Write(const void* data, std::size_t size) {
  if (!ok_) return;
  stream_.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
  if (!stream_.good()) ok_ = false;
}

}  // namespace astmeta
