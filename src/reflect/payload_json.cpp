#include "astmeta/payload_json.hpp"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#include "astmeta/reflect.hpp"

namespace astmeta {
namespace {

// Minimal JSON emitter with optional two-space indentation.
class Emitter {
 public:
  explicit Emitter(bool pretty) : pretty_(pretty) {}

  void BeginObject() { Begin('{'); }
  void EndObject() { End('}'); }
  void BeginArray() { Begin('['); }
  void EndArray() { End(']'); }

  void Key(std::string_view key) {
    BeforeMember();
    Quote(key);
    out_ += pretty_ ? ": " : ":";
    after_key_ = true;
  }

  void String(std::string_view text) {
    BeforeValue();
    Quote(text);
  }

  void Integer(std::int64_t value) {
    BeforeValue();
    out_ += std::to_string(value);
  }

  void Unsigned(std::uint64_t value) {
    BeforeValue();
    out_ += std::to_string(value);
  }

  void Double(double value) {
    BeforeValue();
    if (!std::isfinite(value)) {
      Quote(std::isnan(value) ? "NaN"
                              : (value > 0 ? "Infinity" : "-Infinity"));
      return;
    }
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.17g", value);
    out_ += buffer;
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

  void BeforeMember() {
    if (first_.empty()) return;
    if (!first_.back()) out_ += ',';
    first_.back() = false;
    if (pretty_) {
      out_ += '\n';
      out_.append(static_cast<std::size_t>(depth_) * 2, ' ');
    }
  }

  void BeforeValue() {
    if (after_key_) {
      after_key_ = false;
      return;
    }
    BeforeMember();
  }

  void Quote(std::string_view text) {
    out_ += '"';
    for (char c : text) {
      switch (c) {
        case '"': out_ += "\\\""; break;
        case '\\': out_ += "\\\\"; break;
        case '\b': out_ += "\\b"; break;
        case '\f': out_ += "\\f"; break;
        case '\n': out_ += "\\n"; break;
        case '\r': out_ += "\\r"; break;
        case '\t': out_ += "\\t"; break;
        default:
          if (static_cast<unsigned char>(c) < 0x20) {
            char buffer[8];
            std::snprintf(buffer, sizeof(buffer), "\\u%04x",
                          static_cast<unsigned>(static_cast<unsigned char>(c)));
            out_ += buffer;
          } else {
            out_ += c;
          }
          break;
      }
    }
    out_ += '"';
  }

  std::string out_;
  bool pretty_ = false;
  bool after_key_ = false;
  int depth_ = 0;
  std::vector<bool> first_;
};

// Follows a typedef chain and returns the final type id.
TypeId ResolveAlias(const Schema& schema, TypeId id) {
  for (int depth = 0; depth < 8; ++depth) {
    const TypeDef* def = schema.type_def(id);
    if (def == nullptr || def->kind != TypeKind::Typedef ||
        def->alias_of == kInvalidType) {
      return id;
    }
    id = def->alias_of;
  }
  return id;
}

// Element size in bytes for scalar/record types (typedefs resolved).
std::uint32_t ElementBytes(const Schema& schema, TypeId id) {
  const TypeId resolved = ResolveAlias(schema, id);
  if (const BuiltinInfo* info = builtin_info(resolved)) {
    return static_cast<std::uint32_t>((info->scalar_bits + 7u) / 8u);
  }
  const TypeDef* def = schema.type_def(resolved);
  return def != nullptr ? def->size : 0;
}

class PayloadWriter {
 public:
  PayloadWriter(const Schema& schema, ByteRange payload,
                const PayloadJsonOptions& options)
      : schema_(schema),
        payload_(payload),
        options_(options),
        emitter_(options.pretty) {}
  Result<std::string> Run(TypeId type) {
    const TypeId resolved = ResolveAlias(schema_, type);
    const TypeDef* def = schema_.type_def(resolved);
    if (def == nullptr) {
      return MakeError(ErrorCode::InvalidModel,
                       "type is not a record: " + std::to_string(type));
    }
    if (def->kind != TypeKind::Struct && def->kind != TypeKind::Union) {
      return MakeError(ErrorCode::InvalidModel,
                       "type is not a struct/union: " + def->name);
    }
    if (payload_.size < def->size) {
      return MakeError(ErrorCode::Truncated,
                       "payload is too small: need " +
                           std::to_string(def->size) + " bytes, got " +
                           std::to_string(payload_.size));
    }

    emitter_.BeginObject();
    emitter_.Key("type");
    emitter_.String(def->name);
    emitter_.Key("size");
    emitter_.Unsigned(def->size);
    emitter_.Key("payload_size");
    emitter_.Unsigned(payload_.size);
    emitter_.Key("values");
    const Result<void> body = WriteValue(resolved, 0, 0, std::string());
    if (!body) return body.error();
    emitter_.EndObject();
    return emitter_.Take();
  }

 private:
  static constexpr int kMaxDepth = 32;

  Result<void> WriteValue(TypeId type, std::uint32_t byteOffset, int depth,
                          const std::string& path) {
    if (depth > kMaxDepth) {
      return MakeError(ErrorCode::InvalidModel, "type nesting is too deep");
    }
    const TypeId resolved = ResolveAlias(schema_, type);

    if (const BuiltinInfo* info = builtin_info(resolved)) {
      const std::uint32_t bytes =
          static_cast<std::uint32_t>((info->scalar_bits + 7u) / 8u);
      const Result<void> bounds = RequireBytes(byteOffset, bytes);
      if (!bounds) return bounds;
      const std::uint64_t raw = LoadScalar(payload_.data + byteOffset, bytes);
      switch (info->kind) {
        case TypeKind::Float: {
          if (bytes == 4) {
            const std::uint32_t bits = static_cast<std::uint32_t>(raw);
            float value = 0.0F;
            std::memcpy(&value, &bits, sizeof(value));
            emitter_.Double(value);
          } else {
            double value = 0.0;
            std::memcpy(&value, &raw, sizeof(value));
            emitter_.Double(value);
          }
          return Status{};
        }
        case TypeKind::Int:
        case TypeKind::Char:
        case TypeKind::Bool:
          if (info->int_encoding == IntEncoding::Signed) {
            emitter_.Integer(SignExtend(raw, info->scalar_bits));
          } else {
            emitter_.Unsigned(raw);
          }
          return Status{};
        default:
          return MakeError(ErrorCode::InvalidModel,
                           std::string("unsupported scalar type: ") +
                               std::string(info->name));
      }
    }

    const TypeDef* def = schema_.type_def(resolved);
    if (def == nullptr) {
      return MakeError(ErrorCode::InvalidModel,
                       "unknown type reference: " + std::to_string(resolved));
    }
    if (def->kind == TypeKind::Enum) {
      const std::uint32_t bytes = def->size;
      const Result<void> bounds = RequireBytes(byteOffset, bytes);
      if (!bounds) return bounds;
      const std::uint64_t raw = LoadScalar(payload_.data + byteOffset, bytes);
      const BuiltinInfo* underlying = builtin_info(ResolveAlias(schema_, def->underlying));
      if (underlying != nullptr &&
          underlying->int_encoding == IntEncoding::Signed) {
        emitter_.Integer(SignExtend(raw, bytes * 8));
      } else {
        emitter_.Unsigned(raw);
      }
      return Status{};
    }
    if (def->kind == TypeKind::Union) {
      return WriteRecord(*def, byteOffset, depth, path);
    }
    if (def->kind == TypeKind::Struct) {
      return WriteRecord(*def, byteOffset, depth, path);
    }
    return MakeError(ErrorCode::InvalidModel,
                     "cannot serialize type kind for " + def->name);
  }

  Result<void> WriteRecord(const TypeDef& def, std::uint32_t byteOffset,
                           int depth, const std::string& path) {
    emitter_.BeginObject();
    for (FieldId fieldId : def.fields) {
      if (fieldId >= schema_.fields.size()) continue;
      const Field& field = schema_.fields[fieldId];
      if (field.is_padding) continue;  // anonymous padding is not exposed
      const std::string key =
          field.name.empty() ? "_anonymous_" + std::to_string(fieldId)
                             : field.name;
      const std::string childPath =
          path.empty() ? key : path + "." + key;
      emitter_.Key(key);
      const Result<void> value =
          WriteField(field, byteOffset, depth + 1, childPath);
      if (!value) return value;
    }
    emitter_.EndObject();
    return Status{};
  }

  Result<void> WriteField(const Field& field, std::uint32_t baseByte,
                          int depth, const std::string& path) {
    if (!field.array_dims.empty()) {
      if (TryWriteCharArrayAsString(field, baseByte, path)) return Status{};
      const std::uint32_t elementBytes = ElementBytes(schema_, field.type);
      return WriteArray(field, baseByte + field.offset, elementBytes, 0, 0,
                        depth, path);
    }
    if (field.IsBitfield()) {
      const std::uint64_t absoluteBit =
          static_cast<std::uint64_t>(baseByte) * 8 + field.bit_offset;
      if (absoluteBit + field.bit_width >
          static_cast<std::uint64_t>(payload_.size) * 8) {
        return MakeError(ErrorCode::Truncated,
                         "bit-field out of payload bounds: " + field.name);
      }
      const std::uint64_t raw = LoadBits(payload_.data, static_cast<std::uint32_t>(absoluteBit),
                                         field.bit_width);
      const TypeId resolved = ResolveAlias(schema_, field.type);
      const BuiltinInfo* info = builtin_info(resolved);
      if (info != nullptr && info->int_encoding == IntEncoding::Signed) {
        emitter_.Integer(SignExtend(raw, field.bit_width));
      } else {
        emitter_.Unsigned(raw);
      }
      return Status{};
    }
    return WriteValue(field.type, baseByte + field.offset, depth, path);
  }

  Result<void> WriteArray(const Field& field, std::uint32_t baseByte,
                          std::uint32_t elementBytes, std::size_t dimension,
                          std::uint32_t relativeOffset, int depth,
                          const std::string& path) {
    const std::vector<std::uint32_t>& dims = field.array_dims;
    if (dimension == dims.size()) {
      return WriteValue(field.type, baseByte + relativeOffset, depth, path);
    }
    std::uint64_t stride = elementBytes;
    for (std::size_t i = dimension + 1; i < dims.size(); ++i) {
      stride *= dims[i];
    }
    emitter_.BeginArray();
    for (std::uint32_t index = 0; index < dims[dimension]; ++index) {
      const std::uint32_t offset =
          relativeOffset + static_cast<std::uint32_t>(index * stride);
      const Result<void> item = WriteArray(field, baseByte, elementBytes,
                                           dimension + 1, offset, depth, path);
      if (!item) return item;
    }
    emitter_.EndArray();
    return Status{};
  }

  bool MatchesStringPath(const std::string& path,
                         const std::string& fieldName) const {
    for (const std::string& pattern : options_.string_paths) {
      if (pattern == path) return true;
      if (pattern.find('.') == std::string::npos && pattern == fieldName) {
        return true;
      }
    }
    return false;
  }

  // Emits a NUL-terminated JSON string for 1-D byte arrays when enabled.
  bool TryWriteCharArrayAsString(const Field& field, std::uint32_t baseByte,
                                 const std::string& path) {
    if (!options_.char_arrays_as_strings &&
        !MatchesStringPath(path, field.name)) {
      return false;
    }
    if (field.array_dims.size() != 1 || field.array_dims[0] == 0) return false;
    const TypeId resolved = ResolveAlias(schema_, field.type);
    const BuiltinInfo* info = builtin_info(resolved);
    if (info == nullptr || info->kind == TypeKind::Float) return false;
    if ((info->scalar_bits + 7u) / 8u != 1) return false;
    const std::uint32_t count = field.array_dims[0];
    const std::uint32_t start = baseByte + field.offset;
    if (static_cast<std::uint64_t>(start) + count > payload_.size) return false;
    std::string text;
    for (std::uint32_t i = 0; i < count; ++i) {
      const char ch = static_cast<char>(LoadU8(payload_.data + start + i));
      if (ch == '\0') break;
      text.push_back(ch);
    }
    emitter_.String(text);
    return true;
  }

  Result<void> RequireBytes(std::uint32_t byteOffset, std::uint32_t bytes) {
    const std::uint64_t need =
        static_cast<std::uint64_t>(byteOffset) + bytes;
    if (need > payload_.size) {
      return MakeError(ErrorCode::Truncated,
                       "payload is too small: need " + std::to_string(need) +
                           " bytes, got " + std::to_string(payload_.size));
    }
    return Status{};
  }

  const Schema& schema_;
  ByteRange payload_;
  PayloadJsonOptions options_;
  Emitter emitter_;
};

}  // namespace

Result<std::string> PayloadToJson(const Schema& schema, ByteRange payload,
                                  TypeId type,
                                  const PayloadJsonOptions& options) {
  PayloadWriter writer(schema, payload, options);
  return writer.Run(type);
}

Result<std::string> PayloadToJson(const Schema& schema, ByteRange payload,
                                  std::string_view type_name,
                                  const PayloadJsonOptions& options) {
  const TypeId type = schema.find(type_name);
  if (type == kInvalidType) {
    return MakeError(ErrorCode::InvalidModel,
                     "type not found in schema: " + std::string(type_name));
  }
  return PayloadToJson(schema, payload, type, options);
}

}  // namespace astmeta
