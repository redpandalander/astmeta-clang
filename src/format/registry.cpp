#include <mutex>

#include "astmeta/format.hpp"
#include "builtin_formats.hpp"

namespace astmeta {
namespace {

std::mutex& RegistryMutex() {
  static std::mutex mutex;
  return mutex;
}

}  // namespace

FormatRegistry& FormatRegistry::Instance() {
  static FormatRegistry registry;
  static const bool kRegistered = [] {
    RegisterBuiltinFormats(registry);
    return true;
  }();
  (void)kRegistered;
  return registry;
}

void FormatRegistry::RegisterSerializer(std::unique_ptr<ISerializer> serializer) {
  if (serializer == nullptr) return;
  const std::lock_guard<std::mutex> lock(RegistryMutex());
  serializers_.push_back(std::move(serializer));
}

void FormatRegistry::RegisterDeserializer(
    std::unique_ptr<IDeserializer> deserializer) {
  if (deserializer == nullptr) return;
  const std::lock_guard<std::mutex> lock(RegistryMutex());
  deserializers_.push_back(std::move(deserializer));
}

const ISerializer* FormatRegistry::FindWriter(std::string_view name) const {
  for (const auto& serializer : serializers_) {
    if (serializer->name() == name) return serializer.get();
  }
  return nullptr;
}

const IDeserializer* FormatRegistry::FindReader(std::string_view name) const {
  for (const auto& deserializer : deserializers_) {
    if (deserializer->name() == name) return deserializer.get();
  }
  return nullptr;
}

const IDeserializer* FormatRegistry::Detect(const std::uint8_t* head,
                                            std::size_t size) const {
  for (const auto& deserializer : deserializers_) {
    if (deserializer->Sniff(head, size)) return deserializer.get();
  }
  return nullptr;
}

std::vector<std::string> FormatRegistry::WriterNames() const {
  std::vector<std::string> names;
  names.reserve(serializers_.size());
  for (const auto& serializer : serializers_) {
    names.emplace_back(serializer->name());
  }
  return names;
}

std::vector<std::string> FormatRegistry::ReaderNames() const {
  std::vector<std::string> names;
  names.reserve(deserializers_.size());
  for (const auto& deserializer : deserializers_) {
    names.emplace_back(deserializer->name());
  }
  return names;
}

}  // namespace astmeta
