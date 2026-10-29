#include "astmeta/validate.hpp"

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace astmeta {
namespace {

Error SchemaError(std::string detail) {
  return Error(ErrorCode::InvalidSchema, std::move(detail));
}


std::string FieldName(const Field& field) {
  if (!field.name.empty()) return field.name;
  return field.is_padding ? "<padding>" : "<anonymous>";
}

// Element type width in bytes; returns false if undefined, incomplete, or a typedef cycle.
bool ElementSize(const Schema& schema, TypeId id, std::uint32_t* out, int depth = 0) {
  if (depth > 8) return false;
  if (const BuiltinInfo* info = builtin_info(id)) {
    *out = static_cast<std::uint32_t>((info->scalar_bits + 7u) / 8u);
    return true;
  }
  const TypeDef* def = schema.type_def(id);
  if (def == nullptr) return false;
  if (def->kind == TypeKind::Typedef) {
    if (def->alias_of == kInvalidType) return false;
    return ElementSize(schema, def->alias_of, out, depth + 1);
  }
  *out = def->size;
  return true;
}

// Total field bytes (array dimensions multiplied; a zero-length array is 0 and may only appear at the record tail).
bool FieldBytes(const Schema& schema, const Field& field, std::uint32_t* out) {
  std::uint32_t element = 0;
  if (!ElementSize(schema, field.type, &element)) return false;
  std::uint64_t total = element;
  for (std::uint32_t dim : field.array_dims) {
    total *= dim;
    if (total > 0xFFFFFFFFull) return false;
  }
  *out = static_cast<std::uint32_t>(total);
  return true;
}

// Bit-field storage unit width: only intN_t (8/16/32/64).
bool BitfieldUnitBits(const Schema& schema, TypeId id, std::uint32_t* out) {
  const TypeDef* def = schema.type_def(id);
  if (def != nullptr && def->kind == TypeKind::Typedef) {
    return BitfieldUnitBits(schema, def->alias_of, out);
  }
  const BuiltinInfo* info = builtin_info(id);
  if (info == nullptr) return false;
  if (info->kind != TypeKind::Int) return false;
  if (info->int_encoding == IntEncoding::Bool) return false;
  if (info->scalar_bits != 8 && info->scalar_bits != 16 &&
      info->scalar_bits != 32 && info->scalar_bits != 64) {
    return false;
  }
  *out = info->scalar_bits;
  return true;
}

// Follow the typedef chain to see whether the type resolves to an enum.
bool ResolvesToEnum(const Schema& schema, TypeId id) {
  for (int depth = 0; depth < 8; ++depth) {
    const TypeDef* def = schema.type_def(id);
    if (def == nullptr) return false;
    if (def->kind == TypeKind::Enum) return true;
    if (def->kind != TypeKind::Typedef || def->alias_of == kInvalidType) {
      return false;
    }
    id = def->alias_of;
  }
  return false;
}

// Validate the member layout of a record (struct/union). Returns the first error.
Result<void> ValidateRecord(const Schema& schema, TypeId typeId, const TypeDef& def) {
  const FieldRange range = schema.fields_of(typeId);
  if (range.empty()) {
    // Empty structs only produce a warning in the analyzer; allow them here.
    return Status{};
  }

  std::uint64_t totalBytes = 0;
  std::vector<std::pair<std::uint32_t, std::uint32_t>> spans;
  std::size_t ordinal = 0;
  const std::size_t fieldCount = range.size();

  for (const Field& field : range) {
    ++ordinal;
    if (field.type == kInvalidType) {
      return SchemaError(def.name + "." + FieldName(field) + " has an invalid type reference");
    }
    const TypeDef* fieldType = schema.type_def(field.type);
    if (fieldType != nullptr && !fieldType->is_complete) {
      return SchemaError(def.name + "." + FieldName(field) +
                        " uses incomplete type  by value" + fieldType->name);
    }
    if (ResolvesToEnum(schema, field.type)) {
      return SchemaError(def.name + "." + FieldName(field) +
                         " is an enum type and is not allowed as a member");
    }

    // A zero-length array is a flexible tail and may only be the last member of a record.
    bool hasZeroDim = false;
    for (std::uint32_t dim : field.array_dims) {
      if (dim == 0) hasZeroDim = true;
    }
    if (hasZeroDim && ordinal != fieldCount) {
      return SchemaError(def.name + "." + FieldName(field) +
                         " has a zero-length array that must be the last member");
    }

    std::uint32_t unitBits = 0;
    if (field.IsBitfield()) {
      if (!BitfieldUnitBits(schema, field.type, &unitBits)) {
        return SchemaError(def.name + "." + FieldName(field) +
                           " has a bit-field base type that is not allowed");
      }
      if (field.bit_width > unitBits) {
        return SchemaError(def.name + "." + FieldName(field) + " has bit width " +
                           std::to_string(field.bit_width) + " exceeding " +
                           std::to_string(unitBits));
      }
      continue;
    }

    std::uint32_t bytes = 0;
    if (!FieldBytes(schema, field, &bytes)) {
      return SchemaError(def.name + "." + FieldName(field) +
                        " has a type with unknown width");
    }
    totalBytes += bytes;

    if (def.size != 0 && static_cast<std::uint64_t>(field.offset) + bytes > def.size) {
      return SchemaError(def.name + "." + FieldName(field) + " is out of bounds: offset=" +
                         std::to_string(field.offset) + " size=" +
                         std::to_string(bytes) + " record_size=" +
                         std::to_string(def.size));
    }
    if (def.record_kind == RecordKind::Struct) {
      spans.emplace_back(field.offset, field.offset + bytes);
    }
  }

  // Plain members of a non-union record must not overlap.
  if (def.record_kind == RecordKind::Struct && spans.size() > 1) {
    std::sort(spans.begin(), spans.end());
    for (std::size_t i = 1; i < spans.size(); ++i) {
      if (spans[i].first < spans[i - 1].second) {
        return SchemaError(def.name + " has overlapping member byte ranges");
      }
    }
  }

  // Bit-field segment checks: segment start alignment, no field crossing a unit, span multiple of the unit.
  const Field* data = range.begin();
  const std::size_t count = range.size();
  std::size_t index = 0;
  while (index < count) {
    const Field& first = data[index];
    if (!first.IsBitfield()) {
      ++index;
      continue;
    }

    std::uint32_t unitBits = 0;
    if (!BitfieldUnitBits(schema, first.type, &unitBits)) {
      return SchemaError(def.name + " has a bit-field base type that is not allowed");
    }
    if (first.bit_width > unitBits) {
      return SchemaError(def.name + ". " + FieldName(first) +
                         " has bit width exceeding the storage unit");
    }

    const std::uint32_t segmentStart = first.bit_offset;
    std::uint64_t segmentEnd =
        static_cast<std::uint64_t>(first.bit_offset) + first.bit_width;

    if (segmentStart % 8u != 0) {
      return SchemaError(def.name + " has a bit-field segment starting at bit" +
                         std::to_string(segmentStart) + " which is not byte aligned");
    }

    ++index;
    while (index < count) {
      const Field& next = data[index];
      if (!next.IsBitfield() || next.type != first.type) break;

      if (next.bit_width > unitBits) {
        return SchemaError(def.name + ". " + FieldName(next) +
                           " has bit width exceeding the storage unit");
      }
      // A field must fit entirely inside the current storage unit.
      const std::uint64_t within =
          (static_cast<std::uint64_t>(next.bit_offset) % unitBits +
           unitBits - (static_cast<std::uint64_t>(segmentStart) % unitBits)) %
          unitBits;
      if (within + next.bit_width > unitBits) {
        return SchemaError(def.name + ". " + FieldName(next) +
                           "crosses a storage unit boundary (bit" +
                           std::to_string(next.bit_offset) + ".." +
                           std::to_string(next.bit_offset + next.bit_width) +
                           ", unit " + std::to_string(unitBits) + " bit)");
      }
      segmentEnd = std::max<std::uint64_t>(
          segmentEnd, static_cast<std::uint64_t>(next.bit_offset) + next.bit_width);
      ++index;
    }

    // The segment span must be a multiple of the storage unit width.
    const std::uint64_t span = segmentEnd - segmentStart;
    if (span % unitBits != 0) {
      return SchemaError(def.name + " has bit-field segment span " +
                         std::to_string(span) + " bit, not a multiple of " +
                         std::to_string(unitBits));
    }
    totalBytes += span / 8;
  }

  if (def.record_kind == RecordKind::Union) return Status{};

  if (totalBytes != def.size) {
    return SchemaError(def.name + ": sizeof=" + std::to_string(def.size) +
                       ", member total=" + std::to_string(totalBytes));
  }
  return Status{};
}

}  // namespace

Result<void> Validate(const Schema& schema) {
  if (schema.schema_version_major != kSchemaVersionMajor) {
    return Error(ErrorCode::UnsupportedVersion,
                 "schema major=" + std::to_string(schema.schema_version_major));
  }

  for (std::size_t i = 0; i < schema.types.size(); ++i) {
    const TypeDef& def = schema.types[i];
    if (def.name.empty()) {
      return SchemaError("type #" + std::to_string(i) + " has an empty name");
    }
    for (std::size_t j = 0; j < i; ++j) {
      if (schema.types[j].name == def.name) {
        return SchemaError("duplicate type name: " + def.name);
      }
    }

    const TypeId typeId = static_cast<TypeId>(kFirstUserType + i);

    switch (def.kind) {
      case TypeKind::Typedef: {
        std::uint32_t bytes = 0;
        if (def.alias_of == kInvalidType ||
            !ElementSize(schema, def.alias_of, &bytes)) {
          return SchemaError("typedef " + def.name + "  cannot be resolved to a basic type");
        }
        break;
      }
      case TypeKind::Pointer: {
        if (def.pointee == kInvalidType) {
          return SchemaError("pointer " + def.name + " is missing pointee");
        }
        break;
      }
      case TypeKind::Enum: {
        if (def.underlying == kInvalidType) {
          return SchemaError("enum " + def.name + " is missing an underlying type");
        }
        break;
      }
      case TypeKind::Struct:
      case TypeKind::Union: {
        if (!def.is_complete) {
          return SchemaError("type " + def.name + " is incomplete but used by value");
        }
        if (def.align != 1) {
          return SchemaError(def.name + ": alignof=" + std::to_string(def.align) +
                             ", must be 1");
        }
        const Result<void> record = ValidateRecord(schema, typeId, def);
        if (!record) return record;
        break;
      }
      default:
        break;
    }
  }
  return Status{};
}

// Schema member entry: used by analysis and verify; load() does not call it.
Result<void> Schema::validate() const { return Validate(*this); }

}  // namespace astmeta
