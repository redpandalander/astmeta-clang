#ifndef ASTMETA_FORMAT_HPP
#define ASTMETA_FORMAT_HPP

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "astmeta/model.hpp"

namespace astmeta {

// Serialization options; not written to the semantic layer of the descriptor.
struct FormatOptions {
  bool pretty = false;
  bool with_source = false;
  bool stable_order = false;
  std::string profile;  // json: "model" (default) | "tree"
  bool dump_bits_msb = false;  // only affects bit-number display in the tree view
};

class ByteSink {
 public:
  virtual ~ByteSink() = default;
  virtual void Write(const void* data, std::size_t size) = 0;
  virtual bool ok() const { return true; }
};

class ByteSource {
 public:
  virtual ~ByteSource() = default;
  virtual std::size_t Read(void* data, std::size_t size) = 0;
  virtual bool eof() const = 0;
  virtual std::uint64_t tell() const = 0;
};

// Writes to an in-memory buffer (used by to_bytes and tests).
class VectorSink final : public ByteSink {
 public:
  void Write(const void* data, std::size_t size) override;
  const std::vector<std::uint8_t>& data() const { return data_; }
  std::vector<std::uint8_t> Take();

 private:
  std::vector<std::uint8_t> data_;
};

// Writes to a file (used by save); failures are reported via ok(), no exceptions.
class FileSink final : public ByteSink {
 public:
  explicit FileSink(const std::filesystem::path& path);
  ~FileSink() override;

  void Write(const void* data, std::size_t size) override;
  bool ok() const override { return ok_; }
  const std::string& error() const { return error_; }

 private:
  std::ofstream stream_;
  bool ok_ = false;
  std::string error_;
};

// Read-only in-memory buffer source (used by from_bytes and tests).
class MemorySource final : public ByteSource {
 public:
  MemorySource(const std::uint8_t* data, std::size_t size)
      : data_(data), size_(size) {}

  std::size_t Read(void* data, std::size_t size) override;
  bool eof() const override { return offset_ >= size_; }
  std::uint64_t tell() const override { return offset_; }

 private:
  const std::uint8_t* data_ = nullptr;
  std::size_t size_ = 0;
  std::size_t offset_ = 0;
};

class ISerializer {
 public:
  virtual ~ISerializer() = default;
  virtual std::string_view name() const = 0;
  virtual std::string_view extension() const = 0;
  virtual Status Write(const Schema& schema, ByteSink& sink,
                       const FormatOptions& options) const = 0;
};

class IDeserializer {
 public:
  virtual ~IDeserializer() = default;
  virtual std::string_view name() const = 0;
  virtual bool Sniff(const std::uint8_t* head, std::size_t size) const = 0;
  virtual Result<Schema> Read(ByteSource& source,
                              const FormatOptions& options) const = 0;
};

// Process-wide format registry; built-in backends are registered on first access.
class FormatRegistry {
 public:
  static FormatRegistry& Instance();

  void RegisterSerializer(std::unique_ptr<ISerializer> serializer);
  void RegisterDeserializer(std::unique_ptr<IDeserializer> deserializer);

  const ISerializer* FindWriter(std::string_view name) const;
  const IDeserializer* FindReader(std::string_view name) const;
  const IDeserializer* Detect(const std::uint8_t* head, std::size_t size) const;

  std::vector<std::string> WriterNames() const;
  std::vector<std::string> ReaderNames() const;

 private:
  FormatRegistry() = default;
  FormatRegistry(const FormatRegistry&) = delete;
  FormatRegistry& operator=(const FormatRegistry&) = delete;

  std::vector<std::unique_ptr<ISerializer>> serializers_;
  std::vector<std::unique_ptr<IDeserializer>> deserializers_;
};

// When fmt is "auto": Save uses the extension, Load probes the content.
Result<std::vector<std::uint8_t>> ToBytes(const Schema& schema,
                                          std::string_view fmt,
                                          const FormatOptions& options = {});
Status Save(const Schema& schema, const std::filesystem::path& path,
            std::string_view fmt = "auto", const FormatOptions& options = {});
Result<Schema> Load(const std::filesystem::path& path,
                    std::string_view fmt = "auto",
                    const FormatOptions& options = {});
Result<Schema> FromBytes(const std::uint8_t* data, std::size_t size,
                         std::string_view fmt = "auto",
                         const FormatOptions& options = {});
// Equivalence comparison: ignores format-layer information such as SourceLoc.
bool Equals(const Schema& left, const Schema& right);

}  // namespace astmeta

#endif /* ASTMETA_FORMAT_HPP */
