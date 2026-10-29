// Example 04: look up fields from a metadata file plus a payload buffer.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "astmeta/format.hpp"
#include "astmeta/reflect.hpp"

namespace {

int Run(const char* metaPath, const char* typeName, const char* payloadPath) {
  const auto schema = astmeta::Load(metaPath);
  if (!schema.ok()) {
    std::fprintf(stderr, "%s\n", schema.error().ToString().c_str());
    return 4;
  }

  std::ifstream payload(payloadPath, std::ios::binary);
  if (!payload.is_open()) {
    std::fprintf(stderr, "cannot open payload: %s\n", payloadPath);
    return 2;
  }
  std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(payload)),
                                  std::istreambuf_iterator<char>());

  astmeta::Reflector reflector(*schema, typeName);
  if (!reflector.valid()) {
    std::fprintf(stderr, "type %s not found in metadata file\n", typeName);
    return 3;
  }
  const astmeta::ByteRange buffer{
      reinterpret_cast<const std::byte*>(bytes.data()), bytes.size()};

  const auto values = reflector.All(buffer);
  if (!values.ok()) {
    std::fprintf(stderr, "%s\n", values.error().ToString().c_str());
    return 3;
  }
  for (const auto& entry : *values) {
    std::printf("%s = %s\n", entry.first.c_str(), entry.second.ToString().c_str());
  }
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 4) {
    std::fprintf(stderr, "Usage: 04_reflect_buffer <meta.bin> <type> <payload.bin>\n");
    return 1;
  }
  return Run(argv[1], argv[2], argv[3]);
}
