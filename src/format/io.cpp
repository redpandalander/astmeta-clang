#include "astmeta/format.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace astmeta {
namespace {

constexpr std::size_t kSniffWindow = 512;

}  // namespace

Result<std::vector<std::uint8_t>> ToBytes(const Schema& schema,
                                          std::string_view fmt,
                                          const FormatOptions& options) {
  const ISerializer* writer = FormatRegistry::Instance().FindWriter(fmt);
  if (writer == nullptr) {
    return MakeError(ErrorCode::FormatMismatch,
                     "unsupported output format: " + std::string(fmt));
  }
  VectorSink sink;
  const Status status = writer->Write(schema, sink, options);
  if (!status) return status.error();
  return sink.Take();
}

Status Save(const Schema& schema, const std::filesystem::path& path,
            std::string_view fmt, const FormatOptions& options) {
  const FormatRegistry& registry = FormatRegistry::Instance();
  std::string format(fmt);

  if (format == "auto") {
    const std::string extension = path.extension().string();
    format = "bin";
    if (!extension.empty()) {
      for (const std::string& name : registry.WriterNames()) {
        const ISerializer* candidate = registry.FindWriter(name);
        if (candidate != nullptr && candidate->extension() == extension) {
          format = name;
          break;
        }
      }
    }
  }

  const ISerializer* writer = registry.FindWriter(format);
  if (writer == nullptr) {
    return MakeError(ErrorCode::FormatMismatch, "unsupported output format: " + format);
  }

  FileSink sink(path);
  if (!sink.ok()) {
    return MakeError(ErrorCode::Io,
                     "cannot write file: " + path.string() + " (" + sink.error() + ")");
  }
  const Status status = writer->Write(schema, sink, options);
  if (!status) return status;
  if (!sink.ok()) {
    return MakeError(ErrorCode::Io, "failed to write file: " + path.string());
  }
  return Status{};
}

Result<Schema> Load(const std::filesystem::path& path, std::string_view fmt,
                    const FormatOptions& options) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream.is_open()) {
    return MakeError(ErrorCode::Io, "cannot open input file: " + path.string());
  }
  std::vector<std::uint8_t> data(
      (std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
  if (stream.bad()) {
    return MakeError(ErrorCode::Io, "failed to read input file: " + path.string());
  }
  const astmeta::Result<Schema> result =
      FromBytes(data.data(), data.size(), fmt, options);
  if (!result.ok()) {
    Error error = result.error();
    if (error.location().empty()) error.SetLocation(path.string());
    return error;
  }
  return *result;
}

Result<Schema> FromBytes(const std::uint8_t* data, std::size_t size,
                         std::string_view fmt, const FormatOptions& options) {
  const FormatRegistry& registry = FormatRegistry::Instance();
  const IDeserializer* reader = nullptr;

  if (fmt == "auto") {
    reader = registry.Detect(data, std::min(size, kSniffWindow));
    if (reader == nullptr) {
      return MakeError(ErrorCode::FormatMismatch, "unrecognized descriptor file format");
    }
  } else {
    reader = registry.FindReader(fmt);
    if (reader == nullptr) {
      return MakeError(ErrorCode::FormatMismatch,
                       "unsupported read format: " + std::string(fmt));
    }
  }

  MemorySource source(data, size);
  return reader->Read(source, options);
}

}  // namespace astmeta
