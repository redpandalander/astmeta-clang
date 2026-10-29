// Example 03: custom output format - one registration line is enough, without
// touching core / analyze / CLI.
#include <cstdio>
#include <memory>
#include <string>
#include <string_view>

#include "astmeta/analyze/analyzer.hpp"
#include "astmeta/format.hpp"

namespace {

class TomlWriter final : public astmeta::ISerializer {
 public:
  std::string_view name() const override { return "toml"; }
  std::string_view extension() const override { return ".toml"; }

  astmeta::Status Write(const astmeta::Schema& schema, astmeta::ByteSink& sink,
                        const astmeta::FormatOptions& options) const override {
    (void)options;
    std::string text;
    text += "# astmeta schema, target = \"" + schema.target.triple + "\"\n";
    for (const astmeta::TypeDef& def : schema.types) {
      if (def.kind != astmeta::TypeKind::Struct &&
          def.kind != astmeta::TypeKind::Union) {
        continue;
      }
      text += "\n[[types]]\n";
      text += "name = \"" + def.name + "\"\n";
      text += "size = " + std::to_string(def.size) + "\n";
      text += "align = " + std::to_string(def.align) + "\n";
      for (astmeta::FieldId fieldId : def.fields) {
        if (fieldId >= schema.fields.size()) continue;
        const astmeta::Field& field = schema.fields[fieldId];
        if (field.name.empty()) continue;
        text += "\n  [[types.fields]]\n";
        text += "  name = \"" + field.name + "\"\n";
        text += "  type = " + std::to_string(field.type) + "\n";
        text += "  offset = " + std::to_string(field.offset) + "\n";
        text += "  bit_offset = " + std::to_string(field.bit_offset) + "\n";
        text += "  bit_width = " + std::to_string(field.bit_width) + "\n";
      }
    }
    sink.Write(text.data(), text.size());
    return astmeta::Status{};
  }
};

int Run(const char* headerPath) {
  astmeta::FormatRegistry::Instance().RegisterSerializer(
      std::unique_ptr<astmeta::ISerializer>(new TomlWriter()));

  astmeta::clang::AnalyzerOptions options;
  options.files = {headerPath};
  const auto analyzed = astmeta::clang::Analyze(options);
  if (!analyzed.ok()) {
    std::fprintf(stderr, "%s\n", analyzed.error().ToString().c_str());
    return 1;
  }

  const auto encoded = astmeta::ToBytes(analyzed->schema, "toml");
  if (!encoded.ok()) {
    std::fprintf(stderr, "%s\n", encoded.error().ToString().c_str());
    return 1;
  }
  std::fwrite(encoded->data(), 1, encoded->size(), stdout);
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr, "Usage: 03_custom_format <header.h>\n");
    return 1;
  }
  return Run(argv[1]);
}
