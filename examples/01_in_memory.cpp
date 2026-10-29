// Example 01: pure in-memory analysis - no files written, analyze and read
// fields through reflection directly.
#include <cstdio>
#include <string>
#include <vector>

#include "astmeta/analyze/analyzer.hpp"
#include "astmeta/reflect.hpp"

namespace {

int Run(const char* headerPath) {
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

  const astmeta::Schema& schema = analyzed->schema;
  astmeta::Reflector reflector(schema, "sample_outer_t");
  if (!reflector.valid()) {
    std::fprintf(stderr, "sample_outer_t not found\n");
    return 1;
  }

  const astmeta::TypeDef* outer = schema.type_def(schema.find("sample_outer_t"));
  std::vector<std::byte> packet(outer->size);
  const astmeta::ByteRange buffer{packet.data(), packet.size()};

  reflector.Set(buffer, "hdr", astmeta::FieldValue::FromSigned(7));
  reflector.Set(buffer, "nested.a", astmeta::FieldValue::FromSigned(42));
  reflector.Set(buffer, "nest_arr[1].u8", astmeta::FieldValue::FromUnsigned(0x5A));
  reflector.Set(buffer, "d", astmeta::FieldValue::FromFloat(2.5));

  const auto hdr = reflector.GetAs<std::int32_t>(buffer, "hdr");
  const auto nestedA = reflector.GetAs<std::int32_t>(buffer, "nested.a");
  const auto u8 = reflector.GetAs<std::uint8_t>(buffer, "nest_arr[1].u8");
  const auto d = reflector.GetAs<double>(buffer, "d");
  if (!hdr || !nestedA || !u8 || !d) {
    std::fprintf(stderr, "reflection read failed\n");
    return 1;
  }

  std::printf("hdr=%d nested.a=%d nest_arr[1].u8=%u d=%g\n", *hdr, *nestedA,
              static_cast<unsigned>(*u8), *d);
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr, "Usage: 01_in_memory <header.h>\n");
    return 1;
  }
  return Run(argv[1]);
}
