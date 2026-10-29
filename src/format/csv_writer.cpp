#include <cstdint>
#include <string>
#include <string_view>

#include "astmeta/format.hpp"
#include "astmeta/formats/csv.hpp"
#include "astmeta/schema_sort.hpp"

namespace astmeta {
namespace {

std::string TypeNameOf(const Schema& schema, TypeId id) {
  if (const BuiltinInfo* info = builtin_info(id)) return std::string(info->name);
  const TypeDef* def = schema.type_def(id);
  return def != nullptr ? def->name : std::string("unknown");
}

std::uint32_t ElementBytes(const Schema& schema, TypeId id) {
  TypeId current = id;
  for (int depth = 0; depth < 8; ++depth) {
    if (const BuiltinInfo* info = builtin_info(current)) {
      return static_cast<std::uint32_t>((info->scalar_bits + 7u) / 8u);
    }
    const TypeDef* def = schema.type_def(current);
    if (def == nullptr) return 0;
    if (def->kind == TypeKind::Typedef && def->alias_of != kInvalidType) {
      current = def->alias_of;
      continue;
    }
    return def->size;
  }
  return 0;
}

std::string DimsOf(const std::vector<std::uint32_t>& dims) {
  std::string text;
  for (std::size_t i = 0; i < dims.size(); ++i) {
    if (i != 0) text += "x";
    text += std::to_string(dims[i]);
  }
  return text;
}

class CsvWriter final : public ISerializer {
 public:
  std::string_view name() const override { return "csv"; }
  std::string_view extension() const override { return kCsvExtension; }
  Status Write(const Schema& schema, ByteSink& sink,
               const FormatOptions& options) const override;
};

Status CsvWriter::Write(const Schema& schema, ByteSink& sink,
                        const FormatOptions& options) const {
  if (options.stable_order) {
    FormatOptions normalized = options;
    normalized.stable_order = false;
    return Write(SortedSchema(schema), sink, normalized);
  }
  std::string out =
      "type,field,type_name,offset,size,bit_offset,bit_width,dims,signed\n";

  for (const TypeDef& def : schema.types) {
    if (def.kind != TypeKind::Struct && def.kind != TypeKind::Union) continue;
    for (FieldId fieldId : def.fields) {
      if (fieldId >= schema.fields.size()) continue;
      const Field& field = schema.fields[fieldId];

      std::string signedFlag = "0";
      if (const BuiltinInfo* info = builtin_info(field.type)) {
        signedFlag = info->int_encoding == IntEncoding::Signed ? "1" : "0";
        if (info->kind == TypeKind::Float) signedFlag = "1";
      }

      out += def.name + ",";
      out += field.name;
      out += "," + TypeNameOf(schema, field.type) + ",";
      out += field.IsBitfield() ? "" : std::to_string(field.offset);
      out += ",";
      out += std::to_string(ElementBytes(schema, field.type));
      out += ",";
      out += field.IsBitfield() ? std::to_string(field.bit_offset) : "";
      out += ",";
      out += field.IsBitfield() ? std::to_string(field.bit_width) : "";
      out += ",";
      out += DimsOf(field.array_dims);
      out += ",";
      out += signedFlag;
      out += "\n";
    }
  }

  sink.Write(out.data(), out.size());
  return Status{};
}

}  // namespace

std::unique_ptr<ISerializer> MakeCsvWriter() {
  return std::unique_ptr<ISerializer>(new CsvWriter());
}

}  // namespace astmeta
