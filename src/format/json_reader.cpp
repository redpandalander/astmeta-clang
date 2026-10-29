#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "astmeta/format.hpp"
#include "astmeta/formats/json.hpp"
#include "detect.hpp"
#include "io_internal.hpp"

namespace astmeta {
namespace {

struct JsonValue {
  enum class Kind { Null, Bool, Number, String, Array, Object };

  Kind kind = Kind::Null;
  bool boolean = false;
  bool is_integer = false;
  std::int64_t integer = 0;
  double number = 0.0;
  std::string text;
  std::vector<JsonValue> items;
  std::vector<std::pair<std::string, JsonValue>> members;

  const JsonValue* Find(std::string_view key) const {
    for (const auto& member : members) {
      if (member.first == key) return &member.second;
    }
    return nullptr;
  }
};

Error JsonError(const char* what, std::size_t offset) {
  Error error(ErrorCode::Corrupt, std::string("JSON: ") + what);
  error.SetLocation("offset " + std::to_string(offset));
  return error;
}

int HexDigit(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

void AppendUtf8(std::string* out, unsigned code) {
  if (code < 0x80) {
    out->push_back(static_cast<char>(code));
  } else if (code < 0x800) {
    out->push_back(static_cast<char>(0xC0 | (code >> 6)));
    out->push_back(static_cast<char>(0x80 | (code & 0x3F)));
  } else if (code < 0x10000) {
    out->push_back(static_cast<char>(0xE0 | (code >> 12)));
    out->push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
    out->push_back(static_cast<char>(0x80 | (code & 0x3F)));
  } else {
    out->push_back(static_cast<char>(0xF0 | (code >> 18)));
    out->push_back(static_cast<char>(0x80 | ((code >> 12) & 0x3F)));
    out->push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
    out->push_back(static_cast<char>(0x80 | (code & 0x3F)));
  }
}

class Parser {
 public:
  explicit Parser(std::string_view text) : text_(text) {}

  Result<JsonValue> Parse() {
    SkipSpace();
    Result<JsonValue> value = ParseValue(0);
    if (!value) return value;
    SkipSpace();
    if (pos_ != text_.size()) return JsonError("extra characters at end of input", pos_);
    return value;
  }

 private:
  static constexpr int kMaxDepth = 64;

  void SkipSpace() {
    while (pos_ < text_.size()) {
      const char c = text_[pos_];
      if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
        ++pos_;
      } else {
        break;
      }
    }
  }

  bool Consume(char expected) {
    if (pos_ < text_.size() && text_[pos_] == expected) {
      ++pos_;
      return true;
    }
    return false;
  }

  bool MatchWord(const char* word) {
    const std::size_t length = std::strlen(word);
    if (text_.size() - pos_ < length) return false;
    if (text_.substr(pos_, length) != word) return false;
    pos_ += length;
    return true;
  }

  Result<JsonValue> ParseValue(int depth) {
    if (depth > kMaxDepth) return JsonError("nesting too deep", pos_);
    if (pos_ >= text_.size()) return JsonError("unexpected end of input", pos_);
    const char c = text_[pos_];
    if (c == '{') return ParseObject(depth);
    if (c == '[') return ParseArray(depth);

    JsonValue value;
    if (c == '"') {
      std::string text;
      if (!ParseString(&text)) return JsonError("invalid string", pos_);
      value.kind = JsonValue::Kind::String;
      value.text = std::move(text);
      return value;
    }
    if (c == 't') {
      if (!MatchWord("true")) return JsonError("unknown literal", pos_);
      value.kind = JsonValue::Kind::Bool;
      value.boolean = true;
      return value;
    }
    if (c == 'f') {
      if (!MatchWord("false")) return JsonError("unknown literal", pos_);
      value.kind = JsonValue::Kind::Bool;
      value.boolean = false;
      return value;
    }
    if (c == 'n') {
      if (!MatchWord("null")) return JsonError("unknown literal", pos_);
      return value;
    }
    if (c == '-' || (c >= '0' && c <= '9')) return ParseNumber();
    return JsonError("unrecognized value", pos_);
  }

  Result<JsonValue> ParseObject(int depth) {
    JsonValue value;
    value.kind = JsonValue::Kind::Object;
    ++pos_;  // '{'
    SkipSpace();
    if (Consume('}')) return value;
    for (;;) {
      SkipSpace();
      if (pos_ >= text_.size() || text_[pos_] != '"') {
        return JsonError("object keys must be strings", pos_);
      }
      std::string key;
      if (!ParseString(&key)) return JsonError("invalid key string", pos_);
      SkipSpace();
      if (!Consume(':')) return JsonError("missing ':'", pos_);
      SkipSpace();
      Result<JsonValue> item = ParseValue(depth + 1);
      if (!item) return item;
      value.members.emplace_back(std::move(key), std::move(*item));
      SkipSpace();
      if (Consume(',')) continue;
      if (Consume('}')) return value;
      return JsonError("object is missing ',' or '}'", pos_);
    }
  }

  Result<JsonValue> ParseArray(int depth) {
    JsonValue value;
    value.kind = JsonValue::Kind::Array;
    ++pos_;  // '['
    SkipSpace();
    if (Consume(']')) return value;
    for (;;) {
      SkipSpace();
      Result<JsonValue> item = ParseValue(depth + 1);
      if (!item) return item;
      value.items.push_back(std::move(*item));
      SkipSpace();
      if (Consume(',')) continue;
      if (Consume(']')) return value;
      return JsonError("array is missing ',' or ']'", pos_);
    }
  }

  bool ParseString(std::string* out) {
    if (pos_ >= text_.size() || text_[pos_] != '"') return false;
    ++pos_;
    out->clear();
    while (pos_ < text_.size()) {
      const unsigned char c = static_cast<unsigned char>(text_[pos_++]);
      if (c == '"') return true;
      if (c != '\\') {
        if (c < 0x20) return false;
        out->push_back(static_cast<char>(c));
        continue;
      }
      if (pos_ >= text_.size()) return false;
      const char escape = text_[pos_++];
      switch (escape) {
        case '"': out->push_back('"'); break;
        case '\\': out->push_back('\\'); break;
        case '/': out->push_back('/'); break;
        case 'b': out->push_back('\b'); break;
        case 'f': out->push_back('\f'); break;
        case 'n': out->push_back('\n'); break;
        case 'r': out->push_back('\r'); break;
        case 't': out->push_back('\t'); break;
        case 'u': {
          if (pos_ + 4 > text_.size()) return false;
          unsigned code = 0;
          for (int i = 0; i < 4; ++i) {
            const int digit = HexDigit(text_[pos_ + static_cast<std::size_t>(i)]);
            if (digit < 0) return false;
            code = code * 16 + static_cast<unsigned>(digit);
          }
          pos_ += 4;
          if (code >= 0xD800 && code <= 0xDBFF && pos_ + 6 <= text_.size() &&
              text_[pos_] == '\\' && text_[pos_ + 1] == 'u') {
            unsigned low = 0;
            bool ok = true;
            for (int i = 0; i < 4 && ok; ++i) {
              const int digit = HexDigit(text_[pos_ + 2 + static_cast<std::size_t>(i)]);
              if (digit < 0) ok = false;
              low = low * 16 + static_cast<unsigned>(digit);
            }
            if (ok && low >= 0xDC00 && low <= 0xDFFF) {
              code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
              pos_ += 6;
            }
          }
          AppendUtf8(out, code);
          break;
        }
        default:
          return false;
      }
    }
    return false;
  }

  Result<JsonValue> ParseNumber() {
    const std::size_t start = pos_;
    bool isFloat = false;
    if (text_[pos_] == '-') ++pos_;
    while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') ++pos_;
    if (pos_ < text_.size() && text_[pos_] == '.') {
      isFloat = true;
      ++pos_;
      while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') ++pos_;
    }
    if (pos_ < text_.size() && (text_[pos_] == 'e' || text_[pos_] == 'E')) {
      isFloat = true;
      ++pos_;
      if (pos_ < text_.size() && (text_[pos_] == '+' || text_[pos_] == '-')) ++pos_;
      while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') ++pos_;
    }
    if (pos_ == start) return JsonError("not a number", start);
    const std::string literal(text_.substr(start, pos_ - start));

    JsonValue value;
    value.kind = JsonValue::Kind::Number;
    if (!isFloat) {
      errno = 0;
      const long long parsed = std::strtoll(literal.c_str(), nullptr, 10);
      if (errno == ERANGE) return JsonError("integer out of range", start);
      value.integer = static_cast<std::int64_t>(parsed);
      value.is_integer = true;
      value.number = static_cast<double>(value.integer);
    } else {
      value.number = std::strtod(literal.c_str(), nullptr);
    }
    return value;
  }

  std::string_view text_;
  std::size_t pos_ = 0;
};

bool GetString(const JsonValue& object, const char* key, std::string* out) {
  const JsonValue* value = object.Find(key);
  if (value == nullptr || value->kind != JsonValue::Kind::String) return false;
  *out = value->text;
  return true;
}

bool GetInt(const JsonValue& object, const char* key, std::int64_t* out) {
  const JsonValue* value = object.Find(key);
  if (value == nullptr || value->kind != JsonValue::Kind::Number) return false;
  *out = value->is_integer ? value->integer
                           : static_cast<std::int64_t>(value->number);
  return true;
}

bool GetBool(const JsonValue& object, const char* key, bool* out) {
  const JsonValue* value = object.Find(key);
  if (value == nullptr || value->kind != JsonValue::Kind::Bool) return false;
  *out = value->boolean;
  return true;
}

bool ParseKind(std::string_view text, TypeKind* out) {
  if (text == "struct") { *out = TypeKind::Struct; return true; }
  if (text == "union") { *out = TypeKind::Union; return true; }
  if (text == "enum") { *out = TypeKind::Enum; return true; }
  if (text == "typedef") { *out = TypeKind::Typedef; return true; }
  if (text == "pointer") { *out = TypeKind::Pointer; return true; }
  return false;
}

Result<TypeId> ResolveType(const Schema& schema, const std::string& name) {
  const TypeId id = schema.find(name);
  if (id == kInvalidType) {
    return MakeError(ErrorCode::Corrupt, "unknown type name: " + name);
  }
  return id;
}

Result<Schema> ReadModel(const JsonValue& root) {
  if (root.kind != JsonValue::Kind::Object) {
    return MakeError(ErrorCode::Corrupt, "JSON root must be an object");
  }
  std::string format;
  if (!GetString(root, "format", &format) || format != kJsonFormatTag) {
    return MakeError(ErrorCode::FormatMismatch, "missing format=\"astmeta\"");
  }

  const JsonValue* version = root.Find("schema_version");
  if (version == nullptr || version->kind != JsonValue::Kind::Object) {
    return MakeError(ErrorCode::Corrupt, "missing schema_version object");
  }
  std::int64_t major = 0;
  std::int64_t minor = 0;
  if (!GetInt(*version, "major", &major) || !GetInt(*version, "minor", &minor)) {
    return MakeError(ErrorCode::Corrupt, "incomplete schema_version");
  }
  if (major != kSchemaVersionMajor) {
    return MakeError(ErrorCode::UnsupportedVersion,
                     "schema_version.major=" + std::to_string(major));
  }

  Schema schema;
  schema.schema_version_major = static_cast<std::uint8_t>(major);
  schema.schema_version_minor = static_cast<std::uint8_t>(minor);

  if (const JsonValue* generator = root.Find("generator");
      generator != nullptr && generator->kind == JsonValue::Kind::Object) {
    GetString(*generator, "name", &schema.generator.name);
    GetString(*generator, "version", &schema.generator.version);
    GetString(*generator, "clang", &schema.generator.clang_version);
  }

  if (const JsonValue* target = root.Find("target");
      target != nullptr && target->kind == JsonValue::Kind::Object) {
    GetString(*target, "triple", &schema.target.triple);
    std::int64_t pointerSize = schema.target.pointer_size;
    if (GetInt(*target, "pointer_size", &pointerSize)) {
      schema.target.pointer_size = static_cast<std::uint8_t>(pointerSize);
    }
    GetString(*target, "endian", &schema.target.endian);
    GetString(*target, "bit_order", &schema.target.bit_order);
    GetBool(*target, "char_signed", &schema.target.char_signed);
    std::int64_t pack = schema.target.pack;
    if (GetInt(*target, "pack", &pack)) {
      schema.target.pack = static_cast<std::int32_t>(pack);
    }
    GetString(*target, "bitfield_abi", &schema.target.bitfield_abi);
  }

  const JsonValue* types = root.Find("types");
  if (types == nullptr || types->kind != JsonValue::Kind::Array) {
    return MakeError(ErrorCode::Corrupt, "missing types array");
  }

  // First pass: build type names and the type table (field references may be forward references).
  for (const JsonValue& node : types->items) {
    if (node.kind != JsonValue::Kind::Object) {
      return MakeError(ErrorCode::Corrupt, "types elements must be objects");
    }
    TypeDef def;
    std::string name;
    std::string kind;
    if (!GetString(node, "name", &name)) {
      return MakeError(ErrorCode::Corrupt, "type is missing name");
    }
    if (!GetString(node, "kind", &kind) || !ParseKind(kind, &def.kind)) {
      return MakeError(ErrorCode::Corrupt, "invalid kind for type " + name);
    }
    def.name = name;
    std::int64_t size = 0;
    std::int64_t align = 1;
    GetInt(node, "size", &size);
    GetInt(node, "align", &align);
    def.size = static_cast<std::uint32_t>(size);
    def.align = static_cast<std::uint32_t>(align);
    GetBool(node, "anonymous", &def.is_anonymous);
    bool complete = true;
    if (GetBool(node, "complete", &complete)) def.is_complete = complete;
    if (def.kind == TypeKind::Union) def.record_kind = RecordKind::Union;
    schema.types.push_back(std::move(def));
  }

  // Second pass: fields, enum items, and references.
  for (std::size_t i = 0; i < types->items.size(); ++i) {
    const JsonValue& node = types->items[i];
    TypeDef& def = schema.types[i];
    switch (def.kind) {
      case TypeKind::Struct:
      case TypeKind::Union: {
        const JsonValue* fields = node.Find("fields");
        if (fields == nullptr || fields->kind != JsonValue::Kind::Array) break;
        for (const JsonValue& fieldNode : fields->items) {
          if (fieldNode.kind != JsonValue::Kind::Object) {
            return MakeError(ErrorCode::Corrupt, "field must be an object");
          }
          Field field;
          GetString(fieldNode, "name", &field.name);
          GetBool(fieldNode, "is_padding", &field.is_padding);
          std::string typeName;
          if (!GetString(fieldNode, "type", &typeName)) {
            return MakeError(ErrorCode::Corrupt, "field is missing type");
          }
          const Result<TypeId> resolved = ResolveType(schema, typeName);
          if (!resolved) return resolved.error();
          field.type = *resolved;

          std::int64_t bitOffset = 0;
          std::int64_t bitWidth = 0;
          std::int64_t offset = 0;
          if (GetInt(fieldNode, "bit_offset", &bitOffset)) {
            if (!GetInt(fieldNode, "bit_width", &bitWidth)) {
              return MakeError(ErrorCode::Corrupt, "bitfield is missing bit_width");
            }
            field.bit_offset = static_cast<std::uint32_t>(bitOffset);
            field.bit_width = static_cast<std::uint16_t>(bitWidth);
          } else if (GetInt(fieldNode, "offset", &offset)) {
            field.offset = static_cast<std::uint32_t>(offset);
          } else {
            return MakeError(ErrorCode::Corrupt,
                             "field " + typeName + " is missing offset or bit_offset");
          }

          const JsonValue* dims = fieldNode.Find("dims");
          if (dims != nullptr && dims->kind == JsonValue::Kind::Array) {
            for (const JsonValue& dim : dims->items) {
              if (dim.kind != JsonValue::Kind::Number) {
                return MakeError(ErrorCode::Corrupt, "dims must be an array of numbers");
              }
              field.array_dims.push_back(static_cast<std::uint32_t>(
                  dim.is_integer ? dim.integer : static_cast<std::int64_t>(dim.number)));
            }
          }

          def.fields.push_back(static_cast<FieldId>(schema.fields.size()));
          schema.fields.push_back(std::move(field));
        }
        break;
      }
      case TypeKind::Enum: {
        std::string underlying;
        if (GetString(node, "underlying", &underlying)) {
          const Result<TypeId> resolved = ResolveType(schema, underlying);
          if (!resolved) return resolved.error();
          def.underlying = *resolved;
        }
        const JsonValue* items = node.Find("items");
        if (items != nullptr && items->kind == JsonValue::Kind::Array) {
          for (const JsonValue& itemNode : items->items) {
            EnumItem item;
            if (!GetString(itemNode, "name", &item.name)) {
              return MakeError(ErrorCode::Corrupt, "enum item is missing name");
            }
            std::int64_t value = 0;
            GetInt(itemNode, "value", &value);
            item.value = value;
            def.enumerators.push_back(std::move(item));
          }
        }
        break;
      }
      case TypeKind::Typedef: {
        std::string aliasOf;
        if (GetString(node, "alias_of", &aliasOf)) {
          const Result<TypeId> resolved = ResolveType(schema, aliasOf);
          if (!resolved) return resolved.error();
          def.alias_of = *resolved;
        }
        break;
      }
      case TypeKind::Pointer: {
        std::string pointee;
        if (GetString(node, "pointee", &pointee)) {
          const Result<TypeId> resolved = ResolveType(schema, pointee);
          if (!resolved) return resolved.error();
          def.pointee = *resolved;
        }
        break;
      }
      default:
        break;
    }
  }

  // The top-level enums array is reserved; enum items are inlined with their types.
  return schema;
}

class JsonReader final : public IDeserializer {
 public:
  std::string_view name() const override { return "json"; }
  bool Sniff(const std::uint8_t* head, std::size_t size) const override {
    return SniffJson(head, size);
  }
  Result<Schema> Read(ByteSource& source,
                      const FormatOptions& options) const override;
};

Result<Schema> JsonReader::Read(ByteSource& source,
                                const FormatOptions& options) const {
  (void)options;
  std::vector<std::uint8_t> data;
  ReadAll(source, &data);
  std::string_view text(reinterpret_cast<const char*>(data.data()), data.size());
  if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
      static_cast<unsigned char>(text[1]) == 0xBB &&
      static_cast<unsigned char>(text[2]) == 0xBF) {
    text.remove_prefix(3);
  }
  Result<JsonValue> root = Parser(text).Parse();
  if (!root) return root.error();
  return ReadModel(*root);
}

}  // namespace

std::unique_ptr<IDeserializer> MakeJsonReader() {
  return std::unique_ptr<IDeserializer>(new JsonReader());
}

}  // namespace astmeta
