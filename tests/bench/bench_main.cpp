// Benchmark: analysis and load time for 10,000 members.
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#include "astmeta/analyze/analyzer.hpp"
#include "astmeta/format.hpp"

namespace {

constexpr int kStructCount = 200;
constexpr int kMemberCount = 50;  // 200 x 50 = 10000 members

std::string GenerateHeader() {
  std::string text =
      "#ifndef ASTMETA_BENCH_GENERATED_H\n#define ASTMETA_BENCH_GENERATED_H\n"
      "#include <stdint.h>\n#pragma pack(push, 1)\n";
  for (int s = 0; s < kStructCount; ++s) {
    text += "typedef struct {\n";
    for (int m = 0; m < kMemberCount; ++m) {
      text += "  uint32_t f" + std::to_string(m) + ";\n";
    }
    text += "} bench_" + std::to_string(s) + "_t;\n";
  }
  text += "#pragma pack(pop)\n#endif\n";
  return text;
}

double MsSince(const std::chrono::steady_clock::time_point& start) {
  const auto elapsed = std::chrono::steady_clock::now() - start;
  return std::chrono::duration<double, std::milli>(elapsed).count();
}

}  // namespace

int main() {
  const std::filesystem::path headerPath = "astmeta_bench_generated.h";
  const std::filesystem::path metaPath = "astmeta_bench_meta.bin";

  {
    std::ofstream header(headerPath, std::ios::binary | std::ios::trunc);
    header << GenerateHeader();
    if (!header.good()) {
      std::fprintf(stderr, "cannot write benchmark header file\n");
      return 2;
    }
  }

  astmeta::clang::AnalyzerOptions options;
  options.files = {headerPath};

  const auto analysisStart = std::chrono::steady_clock::now();
  const auto analyzed = astmeta::clang::Analyze(options);
  const double analysisMs = MsSince(analysisStart);

  if (!analyzed.ok()) {
    std::fprintf(stderr, "%s\n", analyzed.error().ToString().c_str());
    return 1;
  }
  if (astmeta::clang::HasErrors(analyzed->diagnostics)) {
    std::fprintf(stderr, "analysis produced error diagnostics\n");
    return 3;
  }

  const auto saveStatus = astmeta::Save(analyzed->schema, metaPath);
  if (!saveStatus.ok()) {
    std::fprintf(stderr, "%s\n", saveStatus.error().ToString().c_str());
    return 2;
  }
  const auto metaSize = std::filesystem::file_size(metaPath);

  double loadMs = 0.0;
  for (int i = 0; i < 5; ++i) {
    const auto loadStart = std::chrono::steady_clock::now();
    const auto loaded = astmeta::Load(metaPath);
    loadMs = MsSince(loadStart);
    if (!loaded.ok()) {
      std::fprintf(stderr, "%s\n", loaded.error().ToString().c_str());
      return 4;
    }
  }

  std::printf("analysis %.1f ms, load %.2f ms, types %zu, fields %zu, bin %llu B\n",
              analysisMs, loadMs, analyzed->schema.types.size(),
              analyzed->schema.fields.size(),
              static_cast<unsigned long long>(metaSize));

  std::error_code error;
  std::filesystem::remove(headerPath, error);
  std::filesystem::remove(metaPath, error);

  // Debug builds only report and never fail (an unoptimized build does not
  // represent release performance); Release builds enforce the budgets above.
#if defined(ASTMETA_BENCH_ENFORCE) && (ASTMETA_BENCH_ENFORCE == 1)
  if (analysisMs >= 300.0) {
    std::fprintf(stderr, "analysis time over budget: %.1f ms >= 300 ms\n", analysisMs);
    return 1;
  }
  if (loadMs >= 5.0) {
    std::fprintf(stderr, "load time over budget: %.2f ms >= 5 ms\n", loadMs);
    return 1;
  }
#endif
  return 0;
}
