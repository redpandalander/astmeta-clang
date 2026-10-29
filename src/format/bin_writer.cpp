#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "astmeta/format.hpp"
#include "astmeta/formats/bin.hpp"
#include "astmeta/schema_sort.hpp"
#include "astmeta/string_table.hpp"
#include "astmeta/version.hpp"
#include "bin_codec.hpp"
#include "crc32.hpp"

namespace astmeta {
namespace {

// kind encoding of the TYPES section.
constexpr std::uint8_t kKindStruct = 0;
constexpr std::uint8_t kKindUnion = 1;
constexpr std::uint8_t kKindEnum = 2;
constexpr std::uint8_t kKindTypedef = 3;
constexpr std::uint8_t kKindPointer = 4;

constexpr std::uint8_t kTypeFlagAnonymous = 1u << 4;
constexpr std::uint8_t kTypeFlagComplete = 1u << 5;

// flag bits of the FIELDS section.
constexpr std::uint8_t kFieldStorageBitfield = 1u << 0;
constexpr std::uint8_t kFieldHasName = 1u << 2;
constexpr std::uint8_t kFieldArray = 1u << 3;
constexpr std::uint8_t kFieldPadding = 1u << 4;

// OPTIONAL subsegment ids.
constexpr std::uint8_t kSubTarget = 1;
constexpr std::uint8_t kSubGenerator = 2;
constexpr std::uint8_t kSubSource = 3;

// Header flag bits.
constexpr std::uint32_t kFlagSource = 1u << 0;
constexpr std::uint32_t kFlagGenerator = 1u << 1;
constexpr std::uint32_t kFlagTarget = 1u << 2;

bool TypeKindByte(const TypeDef& def, std::uint8_t* out) {
  std::uint8_t kind = 0;
  switch (def.kind) {
    case TypeKind::Struct: kind = kKindStruct; break;
    case TypeKind::Union: kind = kKindUnion; break;
    case TypeKind::Enum: kind = kKindEnum; break;
    case TypeKind::Typedef: kind = kKindTypedef; break;
    case TypeKind::Pointer: kind = kKindPointer; break;
    default: return false;
  }
  if (def.is_anonymous) kind |= kTypeFlagAnonymous;
  if (def.is_complete) kind |= kTypeFlagComplete;
  *out = kind;
  return true;
}

void WriteString(std::vector<std::uint8_t>& out, std::string_view text) {
  bin::WriteUleb(out, text.size());
  bin::WriteBytes(out, text.data(), text.size());
}

void AppendSubsegment(std::vector<std::uint8_t>& optional, std::uint8_t id,
                      const std::vector<std::uint8_t>& payload) {
  bin::WriteU8(optional, id);
  bin::WriteU32BE(optional, static_cast<std::uint32_t>(payload.size()));
  optional.insert(optional.end(), payload.begin(), payload.end());
}

class BinWriter final : public ISerializer {
 public:
  std::string_view name() const override { return "bin"; }
  std::string_view extension() const override { return kBinExtension; }
  Status Write(const Schema& schema, ByteSink& sink,
               const FormatOptions& options) const override;
};

Status BinWriter::Write(const Schema& schema, ByteSink& sink,
                        const FormatOptions& options) const {
  if (options.stable_order) {
    FormatOptions normalized = options;
    normalized.stable_order = false;
    return Write(SortedSchema(schema), sink, normalized);
  }

  // 1) String pool: write type names -> field names (skip unnamed) -> enum item names, in type order.
  StringTable strings;
  for (const TypeDef& def : schema.types) {
    strings.Intern(def.name);
    for (FieldId fieldId : def.fields) {
      if (fieldId >= schema.fields.size()) {
        return MakeError(ErrorCode::Internal, "field id out of range");
      }
      const Field& field = schema.fields[fieldId];
      if (!field.name.empty()) strings.Intern(field.name);
    }
    for (const EnumItem& item : def.enumerators) strings.Intern(item.name);
  }

  std::vector<std::uint8_t> stringSection;
  bin::WriteUleb(stringSection, strings.size());
  for (std::uint32_t sid = 0; sid < strings.size(); ++sid) {
    WriteString(stringSection, strings.At(sid));
  }

  // 2) Type table: placeholder patching is handled by the reader; the writer outputs in model order.
  std::vector<std::uint8_t> typeSection;
  std::uint32_t enumIndex = 0;
  std::uint32_t fieldCount = 0;
  for (const TypeDef& def : schema.types) {
    std::uint8_t kindByte = 0;
    if (!TypeKindByte(def, &kindByte)) {
      return MakeError(ErrorCode::InvalidModel,
                       "cannot write kind of type " + def.name + " to bin");
    }
    bin::WriteU8(typeSection, kindByte);
    bin::WriteUleb(typeSection, strings.Intern(def.name));
    bin::WriteUleb(typeSection, def.size);
    bin::WriteUleb(typeSection, def.align);

    switch (def.kind) {
      case TypeKind::Struct:
      case TypeKind::Union: {
        bin::WriteUleb(typeSection, def.fields.size());
        bin::WriteUleb(typeSection, def.fields.empty() ? 0 : def.fields.front());
        fieldCount += static_cast<std::uint32_t>(def.fields.size());
        break;
      }
      case TypeKind::Enum: {
        bin::WriteUleb(typeSection, def.underlying);
        bin::WriteUleb(typeSection, def.enumerators.size());
        bin::WriteUleb(typeSection, enumIndex);
        enumIndex += static_cast<std::uint32_t>(def.enumerators.size());
        break;
      }
      case TypeKind::Typedef: {
        bin::WriteUleb(typeSection, def.alias_of);
        break;
      }
      case TypeKind::Pointer: {
        bin::WriteUleb(typeSection, def.pointee);
        break;
      }
      default: {
        return MakeError(ErrorCode::InvalidModel,
                         "cannot write kind of type " + def.name + " to bin");
      }
    }
  }

  // 3) Field table: offset_delta is the byte position relative to the previous field within a record.
  std::vector<std::uint8_t> fieldSection;
  for (const TypeDef& def : schema.types) {
    std::int64_t previousPosition = 0;
    for (FieldId fieldId : def.fields) {
      const Field& field = schema.fields[fieldId];
      std::uint8_t flags = 0;
      if (field.IsBitfield()) flags |= kFieldStorageBitfield;
      if (!field.name.empty()) flags |= kFieldHasName;
      if (!field.array_dims.empty()) flags |= kFieldArray;
      if (field.is_padding) flags |= kFieldPadding;
      bin::WriteU8(fieldSection, flags);

      if (!field.name.empty()) {
        bin::WriteUleb(fieldSection, strings.Intern(field.name));
      }
      bin::WriteUleb(fieldSection, field.type);

      if (field.IsBitfield()) {
        bin::WriteUleb(fieldSection, field.bit_offset);
        bin::WriteUleb(fieldSection, field.bit_width);
        previousPosition = field.bit_offset / 8;
      } else {
        bin::WriteSleb(fieldSection,
                       static_cast<std::int64_t>(field.offset) - previousPosition);
        previousPosition = field.offset;
      }

      if (!field.array_dims.empty()) {
        bin::WriteUleb(fieldSection, field.array_dims.size());
        for (std::uint32_t dim : field.array_dims) bin::WriteUleb(fieldSection, dim);
      }
    }
  }

  // 4) Enum item table.
  std::vector<std::uint8_t> enumSection;
  for (const TypeDef& def : schema.types) {
    for (const EnumItem& item : def.enumerators) {
      bin::WriteUleb(enumSection, strings.Intern(item.name));
      bin::WriteSleb(enumSection, item.value);
    }
  }

  // 5) OPTIONAL subsegments: TARGET / GENERATOR / (optional) SOURCE.
  std::vector<std::uint8_t> targetPayload;
  WriteString(targetPayload, schema.target.triple);
  bin::WriteU8(targetPayload, schema.target.pointer_size);
  bin::WriteU8(targetPayload, schema.target.endian == "big" ? 1 : 0);
  bin::WriteU8(targetPayload, schema.target.char_signed ? 1 : 0);
  bin::WriteUleb(targetPayload, static_cast<std::uint64_t>(schema.target.pack));
  WriteString(targetPayload, schema.target.bitfield_abi);

  std::vector<std::uint8_t> generatorPayload;
  WriteString(generatorPayload, schema.generator.name);
  WriteString(generatorPayload, schema.generator.version);
  WriteString(generatorPayload, schema.generator.clang_version);

  std::vector<std::uint8_t> optionalSection;
  AppendSubsegment(optionalSection, kSubTarget, targetPayload);
  AppendSubsegment(optionalSection, kSubGenerator, generatorPayload);

  if (options.with_source) {
    std::vector<std::uint8_t> sourcePayload;
    for (const TypeDef& def : schema.types) {
      WriteString(sourcePayload, def.loc.file);
      bin::WriteUleb(sourcePayload, def.loc.line);
      bin::WriteUleb(sourcePayload, def.loc.column);
    }
    AppendSubsegment(optionalSection, kSubSource, sourcePayload);
  }

  // 6) File header and CRC. CRC covers the header (crc field treated as 0) and all known sections.
  std::uint32_t flags = kFlagGenerator | kFlagTarget;
  if (options.with_source) flags |= kFlagSource;

  std::vector<std::uint8_t> header;
  header.reserve(kBinHeaderSize);
  bin::WriteU32BE(header, kBinMagic);
  bin::WriteU8(header, kBinVersionMajor);
  bin::WriteU8(header, kBinVersionMinor);
  bin::WriteU16BE(header, static_cast<std::uint16_t>(kBinHeaderSize));
  bin::WriteU32BE(header, flags);
  bin::WriteU32BE(header, static_cast<std::uint32_t>(schema.types.size()));
  bin::WriteU32BE(header, fieldCount);
  bin::WriteU32BE(header, enumIndex);
  bin::WriteU32BE(header, 0);  // reserved
  bin::WriteU32BE(header, 0);  // crc placeholder

  std::uint32_t crc = Crc32(header.data(), header.size());
  const std::vector<std::uint8_t>* const sections[] = {
      &stringSection, &typeSection, &fieldSection, &enumSection, &optionalSection};
  for (const std::vector<std::uint8_t>* section : sections) {
    std::vector<std::uint8_t> lengthPrefix;
    bin::WriteU32BE(lengthPrefix, static_cast<std::uint32_t>(section->size()));
    crc = Crc32(lengthPrefix.data(), lengthPrefix.size(), crc);
    if (!section->empty()) {
      crc = Crc32(section->data(), section->size(), crc);
    }
  }
  header[28] = static_cast<std::uint8_t>(crc >> 24);
  header[29] = static_cast<std::uint8_t>(crc >> 16);
  header[30] = static_cast<std::uint8_t>(crc >> 8);
  header[31] = static_cast<std::uint8_t>(crc);

  sink.Write(header.data(), header.size());
  for (const std::vector<std::uint8_t>* section : sections) {
    std::vector<std::uint8_t> lengthPrefix;
    bin::WriteU32BE(lengthPrefix, static_cast<std::uint32_t>(section->size()));
    sink.Write(lengthPrefix.data(), lengthPrefix.size());
    if (!section->empty()) sink.Write(section->data(), section->size());
  }
  return Status{};
}

}  // namespace

std::unique_ptr<ISerializer> MakeBinWriter() {
  return std::unique_ptr<ISerializer>(new BinWriter());
}

}  // namespace astmeta
