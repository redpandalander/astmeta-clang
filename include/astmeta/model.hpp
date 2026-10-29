#ifndef ASTMETA_MODEL_HPP
#define ASTMETA_MODEL_HPP

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "astmeta/result.hpp"
#include "astmeta/source_loc.hpp"

namespace astmeta {

// Type id: 0 = Invalid; 1..13 built-in; 14..31 reserved; 32+i = types[i].
using TypeId = std::uint32_t;
using FieldId = std::uint32_t;

inline constexpr TypeId kInvalidType = 0;
inline constexpr TypeId kFirstBuiltinType = 1;
inline constexpr TypeId kLastBuiltinType = 13;
inline constexpr TypeId kFirstUserType = 32;

enum class TypeKind : std::uint8_t {
  Invalid = 0,
  Void,
  Bool,
  Char,
  Int,
  Float,
  Enum,
  Struct,
  Union,
  Typedef,
  Pointer,
};

enum class RecordKind : std::uint8_t { Struct, Union };

enum class IntEncoding : std::uint8_t { Unsigned, Signed, Plain, Bool };

// A member. Bitfields use bit_offset + bit_width; non-bitfields use offset.
struct Field {
  std::string name;                 // empty for anonymous padding
  TypeId type = kInvalidType;       // element type (the element type for arrays)
  std::uint32_t offset = 0;         // byte offset
  std::uint32_t bit_offset = 0;     // bit offset, LSB-first, relative to the record start
  std::uint16_t bit_width = 0;      // 0 means not a bitfield
  std::vector<std::uint32_t> array_dims;
  bool is_padding = false;          // anonymous padding bitfield
  SourceLoc loc;

  bool IsBitfield() const { return bit_width != 0; }
};

// Half-open range over a contiguous run of record members.
struct FieldRange {
  const Field* first = nullptr;
  const Field* last = nullptr;

  const Field* begin() const { return first; }
  const Field* end() const { return last; }
  bool empty() const { return first == last; }
  std::size_t size() const {
    return first == nullptr || last == nullptr
               ? 0
               : static_cast<std::size_t>(last - first);
  }
};

// A read-only byte buffer; the reflection layer only reads from it by offset/bit offset.
struct ByteRange {
  const std::byte* data = nullptr;
  std::size_t size = 0;
};

// Built-in type description (stores only the mapped fixed-width type).
struct BuiltinInfo {
  TypeKind kind = TypeKind::Invalid;
  std::uint8_t scalar_bits = 0;
  IntEncoding int_encoding = IntEncoding::Unsigned;
  std::string_view name;
};

struct EnumItem {
  std::string name;
  std::int64_t value = 0;
};

// Generator information (name/version/clang).
struct GeneratorInfo {
  std::string name;
  std::string version;
  std::string clang_version;
};

// User types (record, typedef, pointer, enum). Built-in types do not occupy the type table.
struct TypeDef {
  std::string name;  // globally unique; duplicates get a location-qualified name
  TypeKind kind = TypeKind::Invalid;
  std::uint32_t size = 0;   // clang_Type_getSizeOf
  std::uint32_t align = 0;  // clang_Type_getAlignOf; validate requires 1 for records
  bool is_anonymous = false;
  bool is_complete = true;

  std::uint8_t scalar_bits = 0;
  IntEncoding int_encoding = IntEncoding::Signed;

  RecordKind record_kind = RecordKind::Struct;
  std::vector<FieldId> fields;  // stored contiguously in Schema::fields

  TypeId underlying = kInvalidType;          // underlying type of the enum
  std::vector<EnumItem> enumerators;         // enum items
  TypeId alias_of = kInvalidType;            // typedef target
  TypeId pointee = kInvalidType;             // pointer target

  SourceLoc loc;
};

// Analysis target: determines layout; not inferred from the host.
struct TargetInfo {
  std::string triple = "x86_64-pc-windows-msvc";
  std::string bitfield_abi = "msvc";
  std::string endian = "little";
  std::string bit_order = "lsb";
  std::uint8_t pointer_size = 8;
  bool char_signed = true;
  std::int32_t pack = 1;
};

inline constexpr std::uint8_t kSchemaVersionMajor = 0;
inline constexpr std::uint8_t kSchemaVersionMinor = 1;

// Complete model of one analysis. Writable during construction, read-only afterwards.
struct Schema {
  std::uint8_t schema_version_major = kSchemaVersionMajor;
  std::uint8_t schema_version_minor = kSchemaVersionMinor;
  TargetInfo target;
  GeneratorInfo generator;
  std::vector<TypeDef> types;
  std::vector<Field> fields;

  // Look up a user type or built-in by name; 0 = not found.
  TypeId find(std::string_view name) const;
  const TypeDef* type_def(TypeId id) const;
  const BuiltinInfo* builtin(TypeId id) const;
  FieldRange fields_of(TypeId id) const;
  const Field* find_field(TypeId id, std::string_view name) const;

  // Checkable part of the schema validation
  Result<void> validate() const;

  // Construction-time API: append a type/field and return its id. The id is derived from size(), preserving the 32 + i encoding.
  TypeId AddType(TypeDef def);
  FieldId AddField(Field field);
};

const BuiltinInfo* builtin_info(TypeId id);
TypeId find_builtin(std::string_view name);

// Look up a built-in id by (kind, bit width, signedness); returns kInvalidType when absent.
// Analysis maps it from the measured width and signedness of the CXType.
TypeId FindBuiltinShape(TypeKind kind, std::uint8_t scalarBits,
                        IntEncoding encoding);

inline bool IsUserType(TypeId id) { return id >= kFirstUserType; }

inline bool IsBuiltin(TypeId id) {
  return id >= kFirstBuiltinType && id <= kLastBuiltinType;
}

}  // namespace astmeta

#endif /* ASTMETA_MODEL_HPP */
