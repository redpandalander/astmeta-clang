#include "astmeta/model.hpp"

#include <cstddef>
#include <string>

namespace astmeta {
namespace {

// Built-in types 1..13, fixed order; TypeId shares the type_ref encoding.
const BuiltinInfo kBuiltins[] = {
    {TypeKind::Void, 0, IntEncoding::Unsigned, "void"},
    {TypeKind::Bool, 1, IntEncoding::Bool, "bool"},
    {TypeKind::Char, 8, IntEncoding::Signed, "char"},
    {TypeKind::Int, 8, IntEncoding::Signed, "int8_t"},
    {TypeKind::Int, 8, IntEncoding::Unsigned, "uint8_t"},
    {TypeKind::Int, 16, IntEncoding::Signed, "int16_t"},
    {TypeKind::Int, 16, IntEncoding::Unsigned, "uint16_t"},
    {TypeKind::Int, 32, IntEncoding::Signed, "int32_t"},
    {TypeKind::Int, 32, IntEncoding::Unsigned, "uint32_t"},
    {TypeKind::Int, 64, IntEncoding::Signed, "int64_t"},
    {TypeKind::Int, 64, IntEncoding::Unsigned, "uint64_t"},
    {TypeKind::Float, 32, IntEncoding::Unsigned, "float"},
    {TypeKind::Float, 64, IntEncoding::Unsigned, "double"},
};

constexpr std::size_t kBuiltinCount = sizeof(kBuiltins) / sizeof(kBuiltins[0]);

static_assert(kBuiltinCount == 13, "there must be 13 built-in types");

}  // namespace

const BuiltinInfo* builtin_info(TypeId id) {
  if (!IsBuiltin(id)) return nullptr;
  return &kBuiltins[id - kFirstBuiltinType];
}

TypeId find_builtin(std::string_view name) {
  for (std::size_t i = 0; i < kBuiltinCount; ++i) {
    if (kBuiltins[i].name == name) {
      return static_cast<TypeId>(kFirstBuiltinType + i);
    }
  }
  return kInvalidType;
}

TypeId FindBuiltinShape(TypeKind kind, std::uint8_t scalarBits,
                        IntEncoding encoding) {
  for (std::size_t i = 0; i < kBuiltinCount; ++i) {
    const BuiltinInfo& info = kBuiltins[i];
    if (info.kind != kind) continue;
    if (kind == TypeKind::Void) return static_cast<TypeId>(kFirstBuiltinType + i);
    if (kind == TypeKind::Bool) return static_cast<TypeId>(kFirstBuiltinType + i);
    if (kind == TypeKind::Char) return static_cast<TypeId>(kFirstBuiltinType + i);
    if (info.scalar_bits != scalarBits) continue;
    if (kind == TypeKind::Float) return static_cast<TypeId>(kFirstBuiltinType + i);
    if (info.int_encoding != encoding) continue;
    return static_cast<TypeId>(kFirstBuiltinType + i);
  }
  return kInvalidType;
}

const BuiltinInfo* Schema::builtin(TypeId id) const { return builtin_info(id); }

const TypeDef* Schema::type_def(TypeId id) const {
  if (!IsUserType(id)) return nullptr;
  const std::size_t index = static_cast<std::size_t>(id - kFirstUserType);
  if (index >= types.size()) return nullptr;
  return &types[index];
}

TypeId Schema::find(std::string_view name) const {
  for (std::size_t i = 0; i < types.size(); ++i) {
    if (types[i].name == name) return static_cast<TypeId>(kFirstUserType + i);
  }
  return find_builtin(name);
}

FieldRange Schema::fields_of(TypeId id) const {
  const TypeDef* def = type_def(id);
  if (def == nullptr || def->fields.empty()) return FieldRange{};

  // FieldRange is a contiguous range; construction appends a type's fields contiguously.
  const FieldId first = def->fields.front();
  const std::size_t count = def->fields.size();
  if (first >= fields.size() || first + count > fields.size()) {
    return FieldRange{};
  }
  for (std::size_t i = 0; i < count; ++i) {
    if (def->fields[i] != first + i) return FieldRange{};
  }
  return FieldRange{fields.data() + first, fields.data() + first + count};
}

const Field* Schema::find_field(TypeId id, std::string_view name) const {
  for (const Field& field : fields_of(id)) {
    if (field.name == name) return &field;
  }
  return nullptr;
}

TypeId Schema::AddType(TypeDef def) {
  types.push_back(std::move(def));
  return static_cast<TypeId>(kFirstUserType + types.size() - 1);
}

FieldId Schema::AddField(Field field) {
  fields.push_back(std::move(field));
  return static_cast<FieldId>(fields.size() - 1);
}

}  // namespace astmeta
