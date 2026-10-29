#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "astmeta/format.hpp"
#include "astmeta/formats/bin.hpp"
#include "astmeta/string_table.hpp"
#include "bin_codec.hpp"
#include "crc32.hpp"
#include "detect.hpp"
#include "io_internal.hpp"

namespace astmeta {
namespace {

constexpr std::uint8_t kKindMask = 0x0F;
constexpr std::uint8_t kKindStruct = 0;
constexpr std::uint8_t kKindUnion = 1;
constexpr std::uint8_t kKindEnum = 2;
constexpr std::uint8_t kKindTypedef = 3;
constexpr std::uint8_t kKindPointer = 4;
constexpr std::uint8_t kTypeFlagAnonymous = 1u << 4;
constexpr std::uint8_t kTypeFlagComplete = 1u << 5;

constexpr std::uint8_t kFieldStorageMask = 0x03;
constexpr std::uint8_t kFieldStorageBitfield = 1;
constexpr std::uint8_t kFieldHasName = 1u << 2;
constexpr std::uint8_t kFieldArray = 1u << 3;
constexpr std::uint8_t kFieldPadding = 1u << 4;

constexpr std::uint8_t kSubTarget = 1;
constexpr std::uint8_t kSubGenerator = 2;
constexpr std::uint8_t kSubSource = 3;

constexpr std::size_t kMaxSections = 5;
constexpr std::uint64_t kMaxDims = 32;

class Cursor {
 public:
  Cursor(const std::uint8_t* data, std::size_t size) : data_(data), size_(size) {}

  bool U8(std::uint8_t* out) {
    if (offset_ >= size_) return false;
    *out = data_[offset_++];
    return true;
  }

  bool U16BE(std::uint16_t* out) {
    std::uint8_t high = 0;
    std::uint8_t low = 0;
    if (!U8(&high) || !U8(&low)) return false;
    *out = static_cast<std::uint16_t>((static_cast<std::uint16_t>(high) << 8) | low);
    return true;
  }

  bool U32BE(std::uint32_t* out) {
    std::uint32_t value = 0;
    for (int i = 0; i < 4; ++i) {
      std::uint8_t byte = 0;
      if (!U8(&byte)) return false;
      value = (value << 8) | byte;
    }
    *out = value;
    return true;
  }

  bool Uleb(std::uint64_t* out) {
    std::uint64_t value = 0;
    int shift = 0;
    for (int i = 0; i < 10; ++i) {
      std::uint8_t byte = 0;
      if (!U8(&byte)) return false;
      if (shift < 64) {
        value |= static_cast<std::uint64_t>(byte & 0x7F) << shift;
      } else if ((byte & 0x7F) != 0) {
        return false;
      }
      if ((byte & 0x80) == 0) {
        *out = value;
        return true;
      }
      shift += 7;
    }
    return false;
  }

  bool Sleb(std::int64_t* out) {
    std::uint64_t zigzag = 0;
    if (!Uleb(&zigzag)) return false;
    *out = static_cast<std::int64_t>(zigzag >> 1) ^ -static_cast<std::int64_t>(zigzag & 1);
    return true;
  }

  bool Skip(std::size_t count) {
    if (count > remaining()) return false;
    offset_ += count;
    return true;
  }

  bool eof() const { return offset_ >= size_; }
  std::size_t remaining() const { return size_ - offset_; }
  std::size_t offset() const { return offset_; }
  const std::uint8_t* position() const { return data_ + offset_; }

 private:
  const std::uint8_t* data_ = nullptr;
  std::size_t size_ = 0;
  std::size_t offset_ = 0;
};


bool ReadString(Cursor& cursor, const StringTable& table, std::string* out) {
  std::uint64_t sid = 0;
  if (!cursor.Uleb(&sid)) return false;
  if (sid >= table.size()) return false;
  *out = table.At(static_cast<std::uint32_t>(sid));
  return true;
}

bool ReadInlineString(Cursor& cursor, std::string* out) {
  std::uint64_t length = 0;
  if (!cursor.Uleb(&length)) return false;
  if (length > cursor.remaining()) return false;
  out->assign(reinterpret_cast<const char*>(cursor.position()),
              static_cast<std::size_t>(length));
  return cursor.Skip(static_cast<std::size_t>(length));
}

bool ValidTypeRef(std::uint64_t ref, std::size_t typeCount) {
  if (ref >= kFirstBuiltinType && ref <= kLastBuiltinType) return true;
  if (ref == kInvalidType) return true;  // content is trusted; only check the encoding does not overflow
  if (ref >= kFirstUserType) {
    return ref - kFirstUserType < typeCount;
  }
  return false;  // 14..31 are reserved
}

class BinReader final : public IDeserializer {
 public:
  std::string_view name() const override { return "bin"; }
  bool Sniff(const std::uint8_t* head, std::size_t size) const override {
    return SniffBin(head, size);
  }
  Result<Schema> Read(ByteSource& source,
                      const FormatOptions& options) const override;
};

Result<Schema> BinReader::Read(ByteSource& source,
                               const FormatOptions& options) const {
  (void)options;
  std::vector<std::uint8_t> data;
  ReadAll(source, &data);

  if (data.size() < kBinHeaderSize) {
    return MakeError(ErrorCode::Truncated, "file is shorter than the 32-byte header");
  }

  Cursor cursor(data.data(), data.size());
  std::uint32_t magic = 0;
  std::uint8_t versionMajor = 0;
  std::uint8_t versionMinor = 0;
  std::uint16_t headerLength = 0;
  std::uint32_t flags = 0;
  std::uint32_t typeCount = 0;
  std::uint32_t fieldCount = 0;
  std::uint32_t enumCount = 0;
  std::uint32_t reserved = 0;
  std::uint32_t storedCrc = 0;
  if (!cursor.U32BE(&magic) || !cursor.U8(&versionMajor) ||
      !cursor.U8(&versionMinor) || !cursor.U16BE(&headerLength) ||
      !cursor.U32BE(&flags) || !cursor.U32BE(&typeCount) ||
      !cursor.U32BE(&fieldCount) || !cursor.U32BE(&enumCount) ||
      !cursor.U32BE(&reserved) || !cursor.U32BE(&storedCrc)) {
    return MakeError(ErrorCode::Truncated, "incomplete file header");
  }
  if (magic != kBinMagic) {
    return MakeError(ErrorCode::FormatMismatch, "magic is not ASTM");
  }
  if (versionMajor != kBinVersionMajor) {
    return MakeError(ErrorCode::UnsupportedVersion,
                     "version_major=" + std::to_string(versionMajor) +
                         ", only supports " + std::to_string(kBinVersionMajor));
  }
  if (headerLength < kBinHeaderSize) {
    return MakeError(ErrorCode::Corrupt, "header_len is less than 32");
  }
  (void)flags;
  (void)reserved;
  if (!cursor.Skip(headerLength - kBinHeaderSize)) {
    return MakeError(ErrorCode::Truncated, "header_len exceeds the file");
  }

  // Sections: u32 length prefix + payload.
  struct Section {
    const std::uint8_t* data = nullptr;
    std::size_t size = 0;
  };
  Section sections[kMaxSections];
  for (Section& section : sections) {
    std::uint32_t length = 0;
    if (!cursor.U32BE(&length)) {
      return MakeError(ErrorCode::Truncated, "section length prefix missing");
    }
    if (length > cursor.remaining()) {
      return MakeError(ErrorCode::Truncated, "section length exceeds the file");
    }
    section.data = cursor.position();
    section.size = length;
    cursor.Skip(length);
  }

  // CRC covers the header (crc field treated as 0) plus all known sections (including length prefixes).
  const std::size_t consumed = cursor.offset();
  const std::uint8_t zeros[4] = {0, 0, 0, 0};
  std::uint32_t crc = Crc32(data.data(), 28);
  crc = Crc32(zeros, sizeof(zeros), crc);
  if (consumed > 32) crc = Crc32(data.data() + 32, consumed - 32, crc);
  if (crc != storedCrc) {
    return MakeError(ErrorCode::CrcMismatch, "CRC mismatch");
  }

  // STRINGS.
  StringTable table;
  {
    Cursor strings(sections[0].data, sections[0].size);
    std::uint64_t count = 0;
    if (!strings.Uleb(&count)) {
      return MakeError(ErrorCode::Corrupt, "STRINGS section is missing the item count");
    }
    if (count > 0xFFFFFFFFull) {
      return MakeError(ErrorCode::Corrupt, "STRINGS item count too large");
    }
    for (std::uint64_t i = 0; i < count; ++i) {
      std::uint64_t length = 0;
      if (!strings.Uleb(&length) || length > strings.remaining()) {
        return MakeError(ErrorCode::Corrupt, "STRINGS string out of range");
      }
      table.Append(std::string(reinterpret_cast<const char*>(strings.position()),
                               static_cast<std::size_t>(length)));
      strings.Skip(static_cast<std::size_t>(length));
    }
  }

  Schema schema;
  schema.schema_version_major = versionMajor;
  schema.schema_version_minor = versionMinor;
  schema.types.resize(typeCount);

  // TYPES.
  std::vector<std::pair<std::uint32_t, std::uint32_t>> recordRanges;
  recordRanges.assign(typeCount, {0, 0});
  {
    Cursor types(sections[1].data, sections[1].size);
    for (std::uint32_t i = 0; i < typeCount; ++i) {
      std::uint8_t kindFlags = 0;
      std::uint64_t nameSid = 0;
      std::uint64_t size = 0;
      std::uint64_t align = 0;
      if (!types.U8(&kindFlags) || !types.Uleb(&nameSid) || !types.Uleb(&size) ||
          !types.Uleb(&align)) {
        return MakeError(ErrorCode::Corrupt, "incomplete TYPES section entry");
      }
      if (nameSid >= table.size()) {
        return MakeError(ErrorCode::Corrupt, "TYPES name id out of range");
      }
      TypeDef& def = schema.types[i];
      def.name = table.At(static_cast<std::uint32_t>(nameSid));
      def.size = static_cast<std::uint32_t>(size);
      def.align = static_cast<std::uint32_t>(align);
      def.is_anonymous = (kindFlags & kTypeFlagAnonymous) != 0;
      def.is_complete = (kindFlags & kTypeFlagComplete) != 0;

      const std::uint8_t kind = kindFlags & kKindMask;
      switch (kind) {
        case kKindStruct:
        case kKindUnion: {
          def.kind = kind == kKindUnion ? TypeKind::Union : TypeKind::Struct;
          def.record_kind =
              kind == kKindUnion ? RecordKind::Union : RecordKind::Struct;
          std::uint64_t count = 0;
          std::uint64_t first = 0;
          if (!types.Uleb(&count) || !types.Uleb(&first)) {
            return MakeError(ErrorCode::Corrupt, "incomplete record field info in TYPES section");
          }
          recordRanges[i] = {static_cast<std::uint32_t>(first),
                             static_cast<std::uint32_t>(count)};
          break;
        }
        case kKindEnum: {
          def.kind = TypeKind::Enum;
          std::uint64_t underlying = 0;
          std::uint64_t count = 0;
          std::uint64_t first = 0;
          if (!types.Uleb(&underlying) || !types.Uleb(&count) ||
              !types.Uleb(&first)) {
            return MakeError(ErrorCode::Corrupt, "incomplete enum info in TYPES section");
          }
          if (!ValidTypeRef(underlying, typeCount)) {
            return MakeError(ErrorCode::Corrupt, "enum underlying type out of range");
          }
          def.underlying = static_cast<TypeId>(underlying);
          if (first + count > enumCount) {
            return MakeError(ErrorCode::Corrupt, "enum item range out of range");
          }
          recordRanges[i] = {static_cast<std::uint32_t>(first),
                             static_cast<std::uint32_t>(count)};
          break;
        }
        case kKindTypedef: {
          def.kind = TypeKind::Typedef;
          std::uint64_t aliasOf = 0;
          if (!types.Uleb(&aliasOf)) {
            return MakeError(ErrorCode::Corrupt, "incomplete typedef info in TYPES section");
          }
          if (!ValidTypeRef(aliasOf, typeCount)) {
            return MakeError(ErrorCode::Corrupt, "typedef target type out of range");
          }
          def.alias_of = static_cast<TypeId>(aliasOf);
          break;
        }
        case kKindPointer: {
          def.kind = TypeKind::Pointer;
          std::uint64_t pointee = 0;
          if (!types.Uleb(&pointee)) {
            return MakeError(ErrorCode::Corrupt, "incomplete pointer info in TYPES section");
          }
          if (!ValidTypeRef(pointee, typeCount)) {
            return MakeError(ErrorCode::Corrupt, "pointer target type out of range");
          }
          def.pointee = static_cast<TypeId>(pointee);
          break;
        }
        default:
          return MakeError(ErrorCode::Corrupt, "unknown kind in TYPES section");
      }
    }
  }

  // FIELDS: offset_delta is the byte position relative to the previous field within a record.
  schema.fields.reserve(fieldCount);
  {
    Cursor fields(sections[2].data, sections[2].size);
    for (std::uint32_t i = 0; i < typeCount; ++i) {
      TypeDef& def = schema.types[i];
      if (def.kind != TypeKind::Struct && def.kind != TypeKind::Union) continue;
      const std::uint32_t first = recordRanges[i].first;
      const std::uint32_t count = recordRanges[i].second;
      if (first != schema.fields.size()) {
        return MakeError(ErrorCode::Corrupt, "record ranges in FIELDS section are not contiguous");
      }
      std::int64_t previous = 0;
      for (std::uint32_t j = 0; j < count; ++j) {
        Field field;
        std::uint8_t fieldFlags = 0;
        if (!fields.U8(&fieldFlags)) {
          return MakeError(ErrorCode::Corrupt, "incomplete FIELDS section entry");
        }
        const std::uint8_t storage = fieldFlags & kFieldStorageMask;
        if (storage > kFieldStorageBitfield) {
          return MakeError(ErrorCode::Corrupt, "unknown storage in FIELDS section");
        }
        if ((fieldFlags & kFieldHasName) != 0) {
          if (!ReadString(fields, table, &field.name)) {
            return MakeError(ErrorCode::Corrupt, "field name id out of range");
          }
        }
        std::uint64_t rawType = 0;
        if (!fields.Uleb(&rawType) || !ValidTypeRef(rawType, typeCount)) {
          return MakeError(ErrorCode::Corrupt, "field type reference out of range");
        }
        field.type = static_cast<TypeId>(rawType);

        if (storage == kFieldStorageBitfield) {
          std::uint64_t bitOffset = 0;
          std::uint64_t bitWidth = 0;
          if (!fields.Uleb(&bitOffset) || !fields.Uleb(&bitWidth)) {
            return MakeError(ErrorCode::Corrupt, "bitfield entry missing offset or width");
          }
          field.bit_offset = static_cast<std::uint32_t>(bitOffset);
          field.bit_width = static_cast<std::uint16_t>(bitWidth);
          previous = static_cast<std::int64_t>(bitOffset / 8);
        } else {
          std::int64_t delta = 0;
          if (!fields.Sleb(&delta)) {
            return MakeError(ErrorCode::Corrupt, "field is missing offset_delta");
          }
          previous += delta;
          if (previous < 0) {
            return MakeError(ErrorCode::Corrupt, "negative field offset");
          }
          field.offset = static_cast<std::uint32_t>(previous);
        }

        if ((fieldFlags & kFieldArray) != 0) {
          std::uint64_t dims = 0;
          if (!fields.Uleb(&dims) || dims > kMaxDims) {
            return MakeError(ErrorCode::Corrupt, "array rank out of range");
          }
          field.array_dims.reserve(static_cast<std::size_t>(dims));
          for (std::uint64_t d = 0; d < dims; ++d) {
            std::uint64_t dim = 0;
            if (!fields.Uleb(&dim) || dim > 0xFFFFFFFFull) {
              return MakeError(ErrorCode::Corrupt, "array dimension out of range");
            }
            field.array_dims.push_back(static_cast<std::uint32_t>(dim));
          }
        }
        field.is_padding = (fieldFlags & kFieldPadding) != 0;

        def.fields.push_back(static_cast<FieldId>(schema.fields.size()));
        schema.fields.push_back(std::move(field));
      }
    }
  }

  // ENUMS: assigned in type order.
  {
    std::vector<EnumItem> items;
    items.reserve(enumCount);
    Cursor enums(sections[3].data, sections[3].size);
    for (std::uint32_t i = 0; i < enumCount; ++i) {
      EnumItem item;
      if (!ReadString(enums, table, &item.name)) {
        return MakeError(ErrorCode::Corrupt, "enum item name id out of range");
      }
      if (!enums.Sleb(&item.value)) {
        return MakeError(ErrorCode::Corrupt, "enum item is missing value");
      }
      items.push_back(std::move(item));
    }
    std::uint32_t cursorIndex = 0;
    for (std::uint32_t i = 0; i < typeCount; ++i) {
      TypeDef& def = schema.types[i];
      if (def.kind != TypeKind::Enum) continue;
      const std::uint32_t first = recordRanges[i].first;
      const std::uint32_t count = recordRanges[i].second;
      if (first != cursorIndex || first + count > items.size()) {
        return MakeError(ErrorCode::Corrupt, "enum item range misaligned");
      }
      def.enumerators.assign(items.begin() + first, items.begin() + first + count);
      cursorIndex += count;
    }
  }

  // OPTIONAL: unknown subsegments are skipped by length.
  {
    Cursor optional(sections[4].data, sections[4].size);
    while (!optional.eof()) {
      std::uint8_t subId = 0;
      std::uint32_t length = 0;
      if (!optional.U8(&subId) || !optional.U32BE(&length)) {
        return MakeError(ErrorCode::Corrupt, "incomplete OPTIONAL subsegment header");
      }
      if (length > optional.remaining()) {
        return MakeError(ErrorCode::Corrupt, "OPTIONAL subsegment length out of range");
      }
      Cursor payload(optional.position(), length);
      if (subId == kSubTarget) {
        if (!ReadInlineString(payload, &schema.target.triple)) {
          return MakeError(ErrorCode::Corrupt, "incomplete triple in TARGET subsegment");
        }
        std::uint8_t pointerSize = 0;
        std::uint8_t endian = 0;
        std::uint8_t charSigned = 0;
        std::uint64_t pack = 0;
        if (!payload.U8(&pointerSize) || !payload.U8(&endian) ||
            !payload.U8(&charSigned) || !payload.Uleb(&pack) ||
            !ReadInlineString(payload, &schema.target.bitfield_abi)) {
          return MakeError(ErrorCode::Corrupt, "incomplete TARGET subsegment");
        }
        schema.target.pointer_size = pointerSize;
        schema.target.endian = endian == 1 ? "big" : "little";
        schema.target.char_signed = charSigned != 0;
        schema.target.pack = static_cast<std::int32_t>(pack);
        schema.target.bit_order = "lsb";
      } else if (subId == kSubGenerator) {
        if (!ReadInlineString(payload, &schema.generator.name) ||
            !ReadInlineString(payload, &schema.generator.version) ||
            !ReadInlineString(payload, &schema.generator.clang_version)) {
          return MakeError(ErrorCode::Corrupt, "incomplete GENERATOR subsegment");
        }
      } else if (subId == kSubSource) {
        for (std::uint32_t i = 0; i < typeCount; ++i) {
          if (!ReadInlineString(payload, &schema.types[i].loc.file)) break;
          std::uint64_t line = 0;
          std::uint64_t column = 0;
          if (!payload.Uleb(&line) || !payload.Uleb(&column)) break;
          schema.types[i].loc.line = static_cast<std::uint32_t>(line);
          schema.types[i].loc.column = static_cast<std::uint32_t>(column);
        }
      }
      optional.Skip(length);
    }
  }

  return schema;
}

}  // namespace

std::unique_ptr<IDeserializer> MakeBinReader() {
  return std::unique_ptr<IDeserializer>(new BinReader());
}

}  // namespace astmeta
