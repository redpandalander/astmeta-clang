#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

#include "astmeta/format.hpp"
#include "astmeta/formats/json.hpp"
#include "astmeta/schema_sort.hpp"
#include "astmeta/version.hpp"

namespace astmeta {
namespace {

std::string_view KindName(TypeKind kind) {
  switch (kind) {
    case TypeKind::Struct: return "struct";
    case TypeKind::Union: return "union";
    case TypeKind::Enum: return "enum";
    case TypeKind::Typedef: return "typedef";
    case TypeKind::Pointer: return "pointer";
    default: return "invalid";
  }
}

std::string_view TypeName(const Schema& schema, TypeId id) {
  if (const BuiltinInfo* info = builtin_info(id)) return info->name;
  if (const TypeDef* def = schema.type_def(id)) return def->name;
  return "invalid";
}

void AppendEscaped(std::string& out, std::string_view text) {
  out += '"';
  for (char c : text) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\b': out += "\\b"; break;
      case '\f': out += "\\f"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (static_cast<unsigned char>(c) < 0x20) {
          char buffer[8];
          std::snprintf(buffer, sizeof(buffer), "\\u%04x",
                        static_cast<unsigned>(static_cast<unsigned char>(c)));
          out += buffer;
        } else {
          out += c;
        }
        break;
    }
  }
  out += '"';
}

// Minimal JSON emitter: tracks first-element state per container and handles commas and indentation.
class Emitter {
 public:
  explicit Emitter(bool pretty) : pretty_(pretty) {}

  void BeginObject() { Begin('{'); }
  void EndObject() { End('}'); }
  void BeginArray() { Begin('['); }
  void EndArray() { End(']'); }

  void Key(std::string_view key) {
    BeforeMember();
    AppendEscaped(out_, key);
    out_ += ':';
    if (pretty_) out_ += ' ';
    afterKey_ = true;
  }

  void String(std::string_view value) {
    BeforeValue();
    AppendEscaped(out_, value);
  }

  void Integer(std::int64_t value) {
    BeforeValue();
    out_ += std::to_string(value);
  }

  void Boolean(bool value) {
    BeforeValue();
    out_ += value ? "true" : "false";
  }

  std::string Take() { return std::move(out_); }

 private:
  void Begin(char open) {
    BeforeValue();
    out_ += open;
    first_.push_back(true);
    ++depth_;
  }

  void End(char close) {
    --depth_;
    const bool first = first_.back();
    first_.pop_back();
    if (pretty_ && !first) {
      out_ += '\n';
      out_.append(static_cast<std::size_t>(depth_) * 2, ' ');
    }
    out_ += close;
  }

  void BeforeValue() {
    if (afterKey_) {
      afterKey_ = false;
      return;  // value follows the key; no comma may be inserted
    }
    BeforeMember();
  }

  void BeforeMember() {
    if (first_.empty()) return;
    if (!first_.back()) out_ += ',';
    first_.back() = false;
    if (pretty_) {
      out_ += '\n';
      out_.append(static_cast<std::size_t>(depth_) * 2, ' ');
    }
  }

  std::string out_;
  bool pretty_ = false;
  bool afterKey_ = false;
  int depth_ = 0;
  std::vector<bool> first_;
};

void WriteTarget(Emitter& emitter, const TargetInfo& target) {
  emitter.BeginObject();
  emitter.Key("triple");
  emitter.String(target.triple);
  emitter.Key("pointer_size");
  emitter.Integer(target.pointer_size);
  emitter.Key("endian");
  emitter.String(target.endian);
  emitter.Key("bit_order");
  emitter.String(target.bit_order);
  emitter.Key("char_signed");
  emitter.Boolean(target.char_signed);
  emitter.Key("pack");
  emitter.Integer(target.pack);
  emitter.Key("bitfield_abi");
  emitter.String(target.bitfield_abi);
  emitter.EndObject();
}

void WriteGenerator(Emitter& emitter, const GeneratorInfo& generator) {
  emitter.BeginObject();
  emitter.Key("name");
  emitter.String(generator.name);
  emitter.Key("version");
  emitter.String(generator.version);
  emitter.Key("clang");
  emitter.String(generator.clang_version);
  emitter.EndObject();
}

void WriteField(Emitter& emitter, const Schema& schema, const Field& field) {
  emitter.BeginObject();
  if (!field.name.empty()) {
    emitter.Key("name");
    emitter.String(field.name);
  }
  if (field.is_padding) {
    emitter.Key("is_padding");
    emitter.Boolean(true);
  }
  emitter.Key("type");
  emitter.String(TypeName(schema, field.type));
  if (field.IsBitfield()) {
    emitter.Key("bit_offset");
    emitter.Integer(field.bit_offset);
    emitter.Key("bit_width");
    emitter.Integer(field.bit_width);
  } else {
    emitter.Key("offset");
    emitter.Integer(field.offset);
  }
  if (!field.array_dims.empty()) {
    emitter.Key("dims");
    emitter.BeginArray();
    for (std::uint32_t dim : field.array_dims) emitter.Integer(dim);
    emitter.EndArray();
  }
  emitter.EndObject();
}

void WriteType(Emitter& emitter, const Schema& schema, std::size_t index,
               const TypeDef& def) {
  emitter.BeginObject();
  emitter.Key("id");
  emitter.Integer(static_cast<std::int64_t>(index));
  emitter.Key("kind");
  emitter.String(KindName(def.kind));
  emitter.Key("name");
  emitter.String(def.name);
  emitter.Key("size");
  emitter.Integer(def.size);
  emitter.Key("align");
  emitter.Integer(def.align);
  if (def.is_anonymous) {
    emitter.Key("anonymous");
    emitter.Boolean(true);
  }
  if (!def.is_complete) {
    emitter.Key("complete");
    emitter.Boolean(false);
  }

  switch (def.kind) {
    case TypeKind::Struct:
    case TypeKind::Union: {
      emitter.Key("fields");
      emitter.BeginArray();
      for (FieldId fieldId : def.fields) {
        if (fieldId >= schema.fields.size()) continue;
        WriteField(emitter, schema, schema.fields[fieldId]);
      }
      emitter.EndArray();
      break;
    }
    case TypeKind::Enum: {
      emitter.Key("underlying");
      emitter.String(TypeName(schema, def.underlying));
      emitter.Key("items");
      emitter.BeginArray();
      for (const EnumItem& item : def.enumerators) {
        emitter.BeginObject();
        emitter.Key("name");
        emitter.String(item.name);
        emitter.Key("value");
        emitter.Integer(item.value);
        emitter.EndObject();
      }
      emitter.EndArray();
      break;
    }
    case TypeKind::Typedef: {
      emitter.Key("alias_of");
      emitter.String(TypeName(schema, def.alias_of));
      break;
    }
    case TypeKind::Pointer: {
      emitter.Key("pointee");
      emitter.String(TypeName(schema, def.pointee));
      break;
    }
    default:
      break;
  }
  emitter.EndObject();
}

TypeId TypeIdOfDef(const Schema& schema, const TypeDef* def) {
  if (def == nullptr || schema.types.empty()) return kInvalidType;
  return static_cast<TypeId>(kFirstUserType + (def - schema.types.data()));
}

void WriteTreeFields(Emitter& emitter, const Schema& schema, TypeId typeId,
                     int depth, std::vector<TypeId>* stack, bool msbBits);

void WriteTreeBit(Emitter& emitter, const TypeDef& owner, const Field& field,
                  bool msbBits) {
  emitter.Key("bit");
  emitter.BeginObject();
  if (msbBits) {
    // For manual verification only: convert LSB bit-stream numbering to an MSB view.
    emitter.Key("msb_offset");
    emitter.Integer(static_cast<std::int64_t>(owner.size) * 8 -
                    field.bit_offset - field.bit_width);
  } else {
    emitter.Key("offset");
    emitter.Integer(field.bit_offset);
  }
  emitter.Key("width");
  emitter.Integer(field.bit_width);
  emitter.EndObject();
}

void WriteTreeFieldValue(Emitter& emitter, const Schema& schema,
                         const TypeDef& owner, const Field& field, int depth,
                         std::vector<TypeId>* stack, bool msbBits) {
  emitter.BeginObject();
  if (!field.name.empty()) {
    emitter.Key("name");
    emitter.String(field.name);
  }
  if (field.is_padding) {
    emitter.Key("is_padding");
    emitter.Boolean(true);
  }
  emitter.Key("type");
  emitter.String(TypeName(schema, field.type));

  if (field.IsBitfield()) {
    WriteTreeBit(emitter, owner, field, msbBits);
  } else {
    emitter.Key("byte");
    emitter.Integer(field.offset);
  }
  if (!field.array_dims.empty()) {
    emitter.Key("dims");
    emitter.BeginArray();
    for (std::uint32_t dim : field.array_dims) emitter.Integer(dim);
    emitter.EndArray();
  }

  const TypeDef* element = schema.type_def(field.type);
  if (element != nullptr && (element->kind == TypeKind::Struct ||
                             element->kind == TypeKind::Union)) {
    const TypeId elementId = TypeIdOfDef(schema, element);
    if (field.array_dims.empty()) {
      WriteTreeFields(emitter, schema, elementId, depth + 1, stack, msbBits);
    } else {
      std::uint32_t total = 1;
      for (std::uint32_t dim : field.array_dims) total *= dim;
      total = std::min<std::uint32_t>(total, 32);  // view cap to avoid huge output
      emitter.Key("array");
      emitter.BeginArray();
      for (std::uint32_t index = 0; index < total; ++index) {
        emitter.BeginObject();
        emitter.Key("index");
        emitter.Integer(index);
        WriteTreeFields(emitter, schema, elementId, depth + 1, stack, msbBits);
        emitter.EndObject();
      }
      emitter.EndArray();
    }
  }
  emitter.EndObject();
}

void WriteTreeFields(Emitter& emitter, const Schema& schema, TypeId typeId,
                     int depth, std::vector<TypeId>* stack, bool msbBits) {
  emitter.Key("fields");
  emitter.BeginObject();

  const TypeDef* def = schema.type_def(typeId);
  const bool cycle =
      std::find(stack->begin(), stack->end(), typeId) != stack->end();
  if (def == nullptr || depth > 6 || cycle) {
    if (cycle) {
      emitter.Key("recursive");
      emitter.Boolean(true);
    }
    emitter.EndObject();
    return;
  }

  stack->push_back(typeId);
  int paddingIndex = 0;
  for (FieldId fieldId : def->fields) {
    if (fieldId >= schema.fields.size()) continue;
    const Field& field = schema.fields[fieldId];
    const std::string key =
        field.name.empty()
            ? "_padding_" + std::to_string(paddingIndex++)
            : field.name;
    emitter.Key(key);
    WriteTreeFieldValue(emitter, schema, *def, field, depth, stack, msbBits);
  }
  stack->pop_back();
  emitter.EndObject();
}

Status WriteTree(const Schema& schema, ByteSink& sink,
                 const FormatOptions& options) {
  Emitter emitter(true);  // the tree view is always pretty
  emitter.BeginObject();
  emitter.Key("format");
  emitter.String("astmeta");
  emitter.Key("profile");
  emitter.String("tree");
  emitter.Key("schema_version");
  emitter.BeginObject();
  emitter.Key("major");
  emitter.Integer(schema.schema_version_major);
  emitter.Key("minor");
  emitter.Integer(schema.schema_version_minor);
  emitter.EndObject();
  emitter.Key("target");
  WriteTarget(emitter, schema.target);
  emitter.Key("types");
  emitter.BeginArray();
  for (std::size_t i = 0; i < schema.types.size(); ++i) {
    const TypeDef& def = schema.types[i];
    if (def.kind != TypeKind::Struct && def.kind != TypeKind::Union) continue;
    emitter.BeginObject();
    emitter.Key("name");
    emitter.String(def.name);
    emitter.Key("kind");
    emitter.String(KindName(def.kind));
    emitter.Key("size");
    emitter.Integer(def.size);
    emitter.Key("align");
    emitter.Integer(def.align);
    std::vector<TypeId> stack;
    WriteTreeFields(emitter, schema, static_cast<TypeId>(kFirstUserType + i), 0,
                    &stack, options.dump_bits_msb);
    emitter.EndObject();
  }
  emitter.EndArray();
  emitter.EndObject();

  const std::string text = emitter.Take();
  sink.Write(text.data(), text.size());
  return Status{};
}

class JsonWriter final : public ISerializer { public:
  std::string_view name() const override { return "json"; }
  std::string_view extension() const override { return kJsonExtension; }
  Status Write(const Schema& schema, ByteSink& sink,
               const FormatOptions& options) const override;
};

Status JsonWriter::Write(const Schema& schema, ByteSink& sink,
                         const FormatOptions& options) const {
  if (options.stable_order) {
    FormatOptions normalized = options;
    normalized.stable_order = false;
    return Write(SortedSchema(schema), sink, normalized);
  }
  if (options.profile == "tree") {
    return WriteTree(schema, sink, options);
  }

  const bool pretty = options.pretty;
  Emitter emitter(pretty);
  emitter.BeginObject();
  emitter.Key("format");
  emitter.String("astmeta");
  emitter.Key("schema_version");
  emitter.BeginObject();
  emitter.Key("major");
  emitter.Integer(schema.schema_version_major);
  emitter.Key("minor");
  emitter.Integer(schema.schema_version_minor);
  emitter.EndObject();
  emitter.Key("generator");
  WriteGenerator(emitter, schema.generator);
  emitter.Key("target");
  WriteTarget(emitter, schema.target);
  emitter.Key("types");
  emitter.BeginArray();
  for (std::size_t i = 0; i < schema.types.size(); ++i) {
    WriteType(emitter, schema, i, schema.types[i]);
  }
  emitter.EndArray();
  emitter.Key("enums");
  emitter.BeginArray();
  emitter.EndArray();
  emitter.EndObject();

  const std::string text = emitter.Take();
  sink.Write(text.data(), text.size());
  return Status{};
}

}  // namespace

std::unique_ptr<ISerializer> MakeJsonWriter() {
  return std::unique_ptr<ISerializer>(new JsonWriter());
}

}  // namespace astmeta
