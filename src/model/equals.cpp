#include "astmeta/format.hpp"

namespace astmeta {
namespace {

bool SameTarget(const TargetInfo& left, const TargetInfo& right) {
  return left.triple == right.triple && left.bitfield_abi == right.bitfield_abi &&
         left.endian == right.endian && left.bit_order == right.bit_order &&
         left.pointer_size == right.pointer_size &&
         left.char_signed == right.char_signed && left.pack == right.pack;
}

bool SameGenerator(const GeneratorInfo& left, const GeneratorInfo& right) {
  return left.name == right.name && left.version == right.version &&
         left.clang_version == right.clang_version;
}

// SourceLoc is format-layer information (FormatOptions::with_source); ignored in comparisons.
bool SameField(const Field& left, const Field& right) {
  return left.name == right.name && left.type == right.type &&
         left.offset == right.offset && left.bit_offset == right.bit_offset &&
         left.bit_width == right.bit_width &&
         left.array_dims == right.array_dims &&
         left.is_padding == right.is_padding;
}

bool SameType(const TypeDef& left, const TypeDef& right) {
  return left.name == right.name && left.kind == right.kind &&
         left.size == right.size && left.align == right.align &&
         left.is_anonymous == right.is_anonymous &&
         left.is_complete == right.is_complete &&
         left.scalar_bits == right.scalar_bits &&
         left.int_encoding == right.int_encoding &&
         left.record_kind == right.record_kind &&
         left.fields == right.fields && left.underlying == right.underlying &&
         left.alias_of == right.alias_of && left.pointee == right.pointee;
}

bool SameEnumerators(const std::vector<EnumItem>& left,
                     const std::vector<EnumItem>& right) {
  if (left.size() != right.size()) return false;
  for (std::size_t i = 0; i < left.size(); ++i) {
    if (left[i].name != right[i].name || left[i].value != right[i].value) {
      return false;
    }
  }
  return true;
}

}  // namespace

bool Equals(const Schema& left, const Schema& right) {
  if (left.schema_version_major != right.schema_version_major ||
      left.schema_version_minor != right.schema_version_minor) {
    return false;
  }
  if (!SameTarget(left.target, right.target)) return false;
  if (!SameGenerator(left.generator, right.generator)) return false;
  if (left.types.size() != right.types.size()) return false;
  for (std::size_t i = 0; i < left.types.size(); ++i) {
    if (!SameType(left.types[i], right.types[i])) return false;
    if (!SameEnumerators(left.types[i].enumerators, right.types[i].enumerators)) {
      return false;
    }
  }
  if (left.fields.size() != right.fields.size()) return false;
  for (std::size_t i = 0; i < left.fields.size(); ++i) {
    if (!SameField(left.fields[i], right.fields[i])) return false;
  }
  return true;
}

}  // namespace astmeta
