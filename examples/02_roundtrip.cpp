// Example 02: round trip - read back the bin and json outputs and compare
// every field.
#include <cstdio>
#include <filesystem>

#include "astmeta/analyze/analyzer.hpp"
#include "astmeta/format.hpp"

namespace {

int Run(const char* headerPath) {
  astmeta::clang::AnalyzerOptions options;
  options.files = {headerPath};
  const auto analyzed = astmeta::clang::Analyze(options);
  if (!analyzed.ok()) {
    std::fprintf(stderr, "%s\n", analyzed.error().ToString().c_str());
    return 1;
  }
  if (astmeta::clang::HasErrors(analyzed->diagnostics)) return 3;

  const std::filesystem::path binPath = "example02_meta.bin";
  const std::filesystem::path jsonPath = "example02_meta.json";

  astmeta::FormatOptions pretty;
  pretty.pretty = true;
  const auto savedBin = astmeta::Save(analyzed->schema, binPath);
  const auto savedJson = astmeta::Save(analyzed->schema, jsonPath, "json", pretty);
  if (!savedBin.ok() || !savedJson.ok()) {
    std::fprintf(stderr, "save failed\n");
    return 2;
  }

  const auto fromBin = astmeta::Load(binPath);
  const auto fromJson = astmeta::Load(jsonPath);
  if (!fromBin.ok() || !fromJson.ok()) {
    std::fprintf(stderr, "load failed\n");
    return 5;
  }

  const bool equal = astmeta::Equals(*fromBin, *fromJson);
  std::printf("bin -> %zu bytes, json -> %zu bytes, equal=%s\n",
              std::filesystem::file_size(binPath),
              std::filesystem::file_size(jsonPath), equal ? "true" : "false");

  std::error_code error;
  std::filesystem::remove(binPath, error);
  std::filesystem::remove(jsonPath, error);
  return equal ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr, "Usage: 02_roundtrip <header.h>\n");
    return 1;
  }
  return Run(argv[1]);
}
