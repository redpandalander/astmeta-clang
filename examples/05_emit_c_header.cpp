// Example 05: analyze a header and emit c-header accessor macros.
#include <cstdio>
#include <filesystem>

#include "astmeta/analyze/analyzer.hpp"
#include "astmeta/format.hpp"

namespace {

int Run(const char* headerPath, const char* outputPath) {
  astmeta::clang::AnalyzerOptions options;
  options.files = {headerPath};
  const auto analyzed = astmeta::clang::Analyze(options);
  if (!analyzed.ok()) {
    std::fprintf(stderr, "%s\n", analyzed.error().ToString().c_str());
    return 1;
  }
  if (astmeta::clang::HasErrors(analyzed->diagnostics)) {
    for (const auto& diagnostic : analyzed->diagnostics) {
      std::fprintf(stderr, "%s\n", astmeta::FormatDiagnostic(diagnostic).c_str());
    }
    return 3;
  }

  const auto saved =
      astmeta::Save(analyzed->schema, outputPath, "c-header");
  if (!saved.ok()) {
    std::fprintf(stderr, "%s\n", saved.error().ToString().c_str());
    return 2;
  }
  std::printf("wrote %s\n", outputPath);
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) {
    std::fprintf(stderr, "Usage: 05_emit_c_header <header.h> <out.h>\n");
    return 1;
  }
  return Run(argv[1], argv[2]);
}
