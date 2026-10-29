#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "astmeta/reflect.hpp"

namespace astmeta {
namespace {

constexpr std::size_t kNpos = std::string_view::npos;

// Element type width in bytes; resolves the typedef chain.
bool ElementBytes(const Schema& schema, TypeId id, std::uint32_t* out,
                  int depth = 0) {
  if (depth > 8) return false;
  if (const BuiltinInfo* info = builtin_info(id)) {
    *out = static_cast<std::uint32_t>((info->scalar_bits + 7u) / 8u);
    return *out != 0;
  }
  const TypeDef* def = schema.type_def(id);
  if (def == nullptr) return false;
  if (def->kind == TypeKind::Typedef) {
    if (def->alias_of == kInvalidType) return false;
    return ElementBytes(schema, def->alias_of, out, depth + 1);
  }
  if (def->kind != TypeKind::Struct && def->kind != TypeKind::Union) return false;
  *out = def->size;
  return true;
}

struct PathSegment {
  std::string name;
  std::vector<std::uint32_t> indices;
};

bool ParsePath(std::string_view path, std::vector<PathSegment>* out) {
  if (path.empty()) return false;
  std::size_t position = 0;
  for (;;) {
    const std::size_t dot = path.find('.', position);
    const std::string_view token =
        path.substr(position, dot == kNpos ? kNpos : dot - position);
    if (token.empty()) return false;

    PathSegment segment;
    const std::size_t bracket = token.find('[');
    const std::string_view name =
        token.substr(0, bracket == kNpos ? kNpos : bracket);
    if (name.empty()) return false;
    segment.name.assign(name.data(), name.size());

    std::size_t index = bracket == kNpos ? token.size() : bracket;
    while (index < token.size()) {
      if (token[index] != '[') return false;
      const std::size_t close = token.find(']', index);
      if (close == kNpos) return false;
      const std::string_view number = token.substr(index + 1, close - index - 1);
      if (number.empty()) return false;
      std::uint32_t value = 0;
      for (char digit : number) {
        if (digit < '0' || digit > '9') return false;
        if (value > 100000u) return false;
        value = value * 10 + static_cast<std::uint32_t>(digit - '0');
      }
      segment.indices.push_back(value);
      index = close + 1;
    }

    out->push_back(std::move(segment));
    if (dot == kNpos) break;
    position = dot + 1;
  }
  return !out->empty();
}

TypeId TypeIdOf(const Schema& schema, const TypeDef* def) {
  if (def == nullptr || schema.types.empty()) return kInvalidType;
  const std::ptrdiff_t index = def - schema.types.data();
  return static_cast<TypeId>(kFirstUserType + index);
}

// Resolve the typedef chain and return the final type (builtin or record).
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

}  // namespace

Reflector::Reflector(const Schema& schema, std::string_view typeName)
    : schema_(schema), type_(schema.find(typeName)) {}

Result<Reflector::Target> Reflector::Resolve(std::string_view path) const {
  if (type_ == kInvalidType) {
    return MakeError(ErrorCode::InvalidModel,
                     "invalid Reflector type name: " +
                         std::string(schema_.type_def(type_) ? "" : "unknown"));
  }
  std::vector<PathSegment> segments;
  if (!ParsePath(path, &segments)) {
    return MakeError(ErrorCode::InvalidModel,
                     "invalid path format: " + std::string(path));
  }

  const TypeDef* current = schema_.type_def(type_);
  if (current == nullptr) {
    return MakeError(ErrorCode::InvalidModel, "root type is not a record");
  }

  std::uint32_t base = 0;
  Target target;
  for (std::size_t i = 0; i < segments.size(); ++i) {
    const PathSegment& segment = segments[i];
    const TypeId currentId = TypeIdOf(schema_, current);
    const Field* field = schema_.find_field(currentId, segment.name);
    if (field == nullptr) {
      return MakeError(ErrorCode::InvalidModel,
                       "field not found: " + segment.name);
    }
    if (field->is_padding) {
      return MakeError(ErrorCode::InvalidModel,
                       "cannot read anonymous padding: " + segment.name);
    }

    std::uint32_t element = 0;
    if (!ElementBytes(schema_, field->type, &element)) {
      return MakeError(ErrorCode::InvalidModel,
                       "field " + segment.name + " has unknown type width");
    }

    const std::vector<std::uint32_t>& dims = field->array_dims;
    if (segment.indices.size() > dims.size()) {
      return MakeError(ErrorCode::InvalidModel,
                       "field " + segment.name + " has too many index dimensions");
    }
    for (std::size_t k = 0; k < segment.indices.size(); ++k) {
      const std::uint32_t index = segment.indices[k];
      if (index >= dims[k]) {
        return MakeError(ErrorCode::InvalidModel,
                         "field " + segment.name + " has an out-of-range index");
      }
      std::uint64_t stride = element;
      for (std::size_t m = k + 1; m < dims.size(); ++m) stride *= dims[m];
      base += static_cast<std::uint32_t>(index * stride);
    }
    if (segment.indices.size() < dims.size()) {
      return MakeError(ErrorCode::InvalidModel,
                       "field " + segment.name + " is an array; the path must provide all indices");
    }

    if (field->IsBitfield()) {
      if (i + 1 != segments.size()) {
        return MakeError(ErrorCode::InvalidModel,
                         "cannot descend into a bit-field: " + segment.name);
      }
      target.isBitfield = true;
      target.bitOffset = static_cast<std::uint64_t>(base) * 8 + field->bit_offset;
      target.byteOffset = base + field->bit_offset / 8;
    } else {
      base += field->offset;
      target.byteOffset = base;
      target.bitOffset = static_cast<std::uint64_t>(base) * 8;
    }

    target.field = field;
    target.type = field->type;

    if (i + 1 < segments.size()) {
      const TypeDef* next = schema_.type_def(ResolveAlias(schema_, field->type));
      if (next == nullptr ||
          (next->kind != TypeKind::Struct && next->kind != TypeKind::Union)) {
        return MakeError(ErrorCode::InvalidModel,
                         "path crosses a non-record type: " + segment.name);
      }
      current = next;
    }
  }
  return target;
}

Result<FieldValue> Reflector::Get(ByteRange buffer, std::string_view path) const {
  const Result<Target> resolved = Resolve(path);
  if (!resolved) return resolved.error();
  const Target& target = *resolved;

  const TypeId scalarType = ResolveAlias(schema_, target.type);
  const BuiltinInfo* info = builtin_info(scalarType);
  if (info == nullptr) {
    return MakeError(ErrorCode::InvalidModel,
                     "path does not end at a scalar: " + std::string(path));
  }
  if (info->kind != TypeKind::Int && info->kind != TypeKind::Char &&
      info->kind != TypeKind::Float) {
    return MakeError(ErrorCode::InvalidModel,
                     "the path target type cannot be read as a scalar");
  }
  const std::uint32_t bytes =
      static_cast<std::uint32_t>((info->scalar_bits + 7u) / 8u);

  if (target.isBitfield) {
    if (info->kind == TypeKind::Float) {
      return MakeError(ErrorCode::InvalidModel, "bit-fields do not support floating-point types");
    }
    const std::uint32_t width = target.field->bit_width;
    if (static_cast<std::uint64_t>(buffer.size) * 8 <
        target.bitOffset + width) {
      return MakeError(ErrorCode::InvalidModel,
                       "read out of bounds: need bit" + std::to_string(target.bitOffset) +
                           "+" + std::to_string(width) + ", buffer " +
                           std::to_string(buffer.size) + " bytes");
    }
    const std::uint64_t raw = LoadBits(buffer.data, target.bitOffset, width);
    if (info->int_encoding == IntEncoding::Signed) {
      return FieldValue::FromSigned(SignExtend(raw, width));
    }
    return FieldValue::FromUnsigned(raw);
  }

  if (static_cast<std::uint64_t>(target.byteOffset) + bytes > buffer.size) {
    return MakeError(ErrorCode::InvalidModel,
                     "read out of bounds: offset=" + std::to_string(target.byteOffset) +
                         " size=" + std::to_string(bytes) + ", buffer " +
                         std::to_string(buffer.size) + " bytes");
  }
  const std::uint64_t raw =
      LoadScalar(buffer.data + target.byteOffset, bytes);

  if (info->kind == TypeKind::Float) {
    if (bytes == 4) {
      const std::uint32_t bits = static_cast<std::uint32_t>(raw);
      float value = 0.0F;
      std::memcpy(&value, &bits, sizeof(value));
      return FieldValue::FromFloat(value);
    }
    if (bytes == 8) {
      double value = 0.0;
      std::memcpy(&value, &raw, sizeof(value));
      return FieldValue::FromFloat(value);
    }
    return MakeError(ErrorCode::InvalidModel, "unsupported floating-point width");
  }

  if (info->int_encoding == IntEncoding::Signed) {
    return FieldValue::FromSigned(SignExtend(raw, info->scalar_bits));
  }
  return FieldValue::FromUnsigned(raw);
}

Result<void> Reflector::Set(ByteRange buffer, std::string_view path,
                            const FieldValue& value) const {
  const Result<Target> resolved = Resolve(path);
  if (!resolved) return resolved.error();
  const Target& target = *resolved;

  const TypeId scalarType = ResolveAlias(schema_, target.type);
  const BuiltinInfo* info = builtin_info(scalarType);
  if (info == nullptr) {
    return MakeError(ErrorCode::InvalidModel, "path does not end at a scalar");
  }
  const std::uint32_t bytes =
      static_cast<std::uint32_t>((info->scalar_bits + 7u) / 8u);

  if (target.isBitfield) {
    const std::uint32_t width = target.field->bit_width;
    if (static_cast<std::uint64_t>(buffer.size) * 8 <
        target.bitOffset + width) {
      return MakeError(ErrorCode::InvalidModel, "write out of bounds");
    }
    std::uint64_t raw = 0;
    if (value.kind == FieldValueKind::Unsigned) {
      raw = value.unsignedValue;
    } else if (value.kind == FieldValueKind::Signed) {
      raw = static_cast<std::uint64_t>(value.signedValue);
    } else {
      return MakeError(ErrorCode::InvalidModel, "bit-fields accept integers only");
    }
    StoreBits(const_cast<std::byte*>(buffer.data), target.bitOffset, width, raw);
    return Status{};
  }

  if (static_cast<std::uint64_t>(target.byteOffset) + bytes > buffer.size) {
    return MakeError(ErrorCode::InvalidModel, "write out of bounds");
  }
  std::byte* destination =
      const_cast<std::byte*>(buffer.data) + target.byteOffset;

  if (info->kind == TypeKind::Float) {
    if (value.kind == FieldValueKind::Floating) {
      if (bytes == 4) {
        const float narrowed = static_cast<float>(value.floatValue);
        std::uint32_t bits = 0;
        std::memcpy(&bits, &narrowed, sizeof(bits));
        StoreScalar(destination, bytes, bits);
        return Status{};
      }
      if (bytes == 8) {
        const double widened = value.floatValue;
        std::uint64_t bits = 0;
        std::memcpy(&bits, &widened, sizeof(bits));
        StoreScalar(destination, bytes, bits);
        return Status{};
      }
    }
    return MakeError(ErrorCode::InvalidModel, "floating-point field requires a floating-point value");
  }

  std::uint64_t raw = 0;
  if (value.kind == FieldValueKind::Unsigned) {
    raw = value.unsignedValue;
  } else if (value.kind == FieldValueKind::Signed) {
    raw = static_cast<std::uint64_t>(value.signedValue);
  } else {
    return MakeError(ErrorCode::InvalidModel, "integer field requires an integer value");
  }
  StoreScalar(destination, bytes, raw);
  return Status{};
}

Result<std::vector<std::pair<std::string, FieldValue>>> Reflector::All(
    ByteRange buffer) const {
  if (type_ == kInvalidType) {
    return MakeError(ErrorCode::InvalidModel, "invalid Reflector type name");
  }
  std::vector<std::pair<std::string, FieldValue>> values;
  for (const Field& field : schema_.fields_of(type_)) {
    if (field.is_padding) continue;              // anonymous padding is not iterated
    if (!field.array_dims.empty()) continue;     // arrays require an explicit path
    const Result<FieldValue> value = Get(buffer, field.name);
    if (!value) continue;                        // nested records cannot be read directly
    values.emplace_back(field.name, *value);
  }
  return values;
}

}  // namespace astmeta
