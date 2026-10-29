#ifndef ASTMETA_ANALYZE_ANALYZER_HPP
#define ASTMETA_ANALYZE_ANALYZER_HPP

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "astmeta/analyze/diagnostic.hpp"
#include "astmeta/model.hpp"
#include "astmeta/result.hpp"

namespace astmeta {
namespace clang {

// Analyzer options
struct AnalyzerOptions {
  std::vector<std::filesystem::path> files;
  std::vector<std::filesystem::path> includes;
  std::vector<std::string> defines;  // "NAME" or "NAME=VALUE"
  std::string languageStandard = "c11";
  std::string target = "x86_64-pc-windows-msvc";
  std::string resourceDir;  // empty = derived from the executable path
  std::vector<std::string> extraArgs;
  bool analyzeAll = false;      // --all
  std::string anchor;           // --anchor=NAME
  std::string includeFilter;    // --include-filter=GLOB
  bool warningsAsErrors = false;  // --Werror
};

struct AnalyzeResult {
  Schema schema;
  std::vector<Diagnostic> diagnostics;
  std::string clangVersion;
};

// The target must be specified by the user and be in the supported set.
bool IsSupportedTarget(std::string_view target);
std::vector<std::string> SupportedTargets();

bool HasErrors(const std::vector<Diagnostic>& diagnostics);

// Analysis entry point; failures return an error.
Result<AnalyzeResult> Analyze(const AnalyzerOptions& options);

}  // namespace clang
}  // namespace astmeta

#endif /* ASTMETA_ANALYZE_ANALYZER_HPP */
