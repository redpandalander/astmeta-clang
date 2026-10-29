#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <vector>

#include "astmeta/analyze/analyzer.hpp"
#include "astmeta/analyze/diagnostic.hpp"
#include "crc32.hpp"
#include "detect.hpp"
#include "pack_scan.hpp"
#include "resource_dir.hpp"
#include "scope_filter.hpp"

#include "astmeta/format.hpp"
#include "astmeta/model.hpp"
#include "astmeta/payload_json.hpp"
#include "astmeta/reflect.hpp"
#include "astmeta/string_table.hpp"
#include "astmeta/validate.hpp"
#include "astmeta/version.hpp"

namespace {

int g_checks = 0;
int g_failures = 0;

void Check(bool condition, const char* expression, int line) {
  ++g_checks;
  if (!condition) {
    ++g_failures;
    std::printf("FAIL main.cpp:%d: %s\n", line, expression);
  }
}

#define CHECK(expr) Check((expr), #expr, __LINE__)

bool Contains(const std::string& text, const char* needle) {
  return text.find(needle) != std::string::npos;
}

using astmeta::Field;
using astmeta::IntEncoding;
using astmeta::RecordKind;
using astmeta::Schema;
using astmeta::TypeDef;
using astmeta::TypeId;
using astmeta::TypeKind;

constexpr TypeId kInt8 = 4;
constexpr TypeId kUInt8 = 5;
constexpr TypeId kInt32 = 8;
constexpr TypeId kUInt32 = 9;
constexpr TypeId kDouble = 13;

Field MakeField(const char* name, TypeId type, std::uint32_t offset) {
  Field field;
  field.name = name;
  field.type = type;
  field.offset = offset;
  return field;
}

Field MakeBitfield(const char* name, TypeId type, std::uint32_t bitOffset,
                   std::uint16_t bitWidth, bool padding = false) {
  Field field;
  field.name = padding ? std::string() : std::string(name);
  field.type = type;
  field.bit_offset = bitOffset;
  field.bit_width = bitWidth;
  field.is_padding = padding;
  return field;
}

// Sample schema used by the golden/model tests.
Schema MakeSampleSchema() {
  Schema schema;
  schema.generator = {"astmeta", "0.1.0", "20.1.1"};
  schema.target.triple = "x86_64-pc-windows-msvc";

  TypeDef base;
  base.name = "sample_base_t";
  base.kind = TypeKind::Struct;
  base.record_kind = RecordKind::Struct;
  base.size = 20;
  base.align = 1;
  base.is_complete = true;
  schema.AddType(base);

  TypeDef outer;
  outer.name = "sample_outer_t";
  outer.kind = TypeKind::Struct;
  outer.record_kind = RecordKind::Struct;
  outer.size = 72;
  outer.align = 1;
  outer.is_complete = true;
  schema.AddType(outer);

  const TypeId baseType = astmeta::kFirstUserType;

  Field s = MakeField("s", kInt8, 4);
  s.array_dims.push_back(3);
  Field arr = MakeField("arr", 7 /* uint16_t */, 7);
  arr.array_dims.push_back(4);

  const Field baseFields[] = {
      MakeField("a", kInt32, 0),
      s,
      arr,
      MakeBitfield("bf1", kUInt32, 120, 1),
      MakeBitfield("bf2", kUInt32, 121, 7),
      MakeBitfield("bf3", kUInt32, 128, 5),
      MakeBitfield("", kUInt32, 133, 19, true),
      MakeField("u8", kUInt8, 19),
  };
  for (const Field& field : baseFields) {
    schema.types[0].fields.push_back(schema.AddField(field));
  }

  Field nestArr = MakeField("nest_arr", baseType, 24);
  nestArr.array_dims.push_back(2);
  const Field outerFields[] = {
      MakeField("hdr", kInt32, 0),
      MakeField("nested", baseType, 4),
      nestArr,
      MakeField("d", kDouble, 64),
  };
  for (const Field& field : outerFields) {
    schema.types[1].fields.push_back(schema.AddField(field));
  }
  return schema;
}

void TestBuiltins() {
  CHECK(astmeta::builtin_info(1) != nullptr);
  CHECK(astmeta::builtin_info(1)->kind == TypeKind::Void);
  CHECK(astmeta::builtin_info(8)->scalar_bits == 32);
  CHECK(astmeta::builtin_info(8)->int_encoding == IntEncoding::Signed);
  CHECK(astmeta::builtin_info(9)->int_encoding == IntEncoding::Unsigned);
  CHECK(astmeta::builtin_info(12)->kind == TypeKind::Float);
  CHECK(astmeta::builtin_info(13)->scalar_bits == 64);
  CHECK(astmeta::builtin_info(0) == nullptr);
  CHECK(astmeta::builtin_info(14) == nullptr);
  CHECK(astmeta::builtin_info(32) == nullptr);
  CHECK(astmeta::find_builtin("uint16_t") == 7);
  CHECK(astmeta::find_builtin("nope") == astmeta::kInvalidType);

  // Look up builtins by shape.
  CHECK(astmeta::FindBuiltinShape(astmeta::TypeKind::Int, 8,
                                  astmeta::IntEncoding::Signed) == 4);
  CHECK(astmeta::FindBuiltinShape(astmeta::TypeKind::Int, 32,
                                  astmeta::IntEncoding::Unsigned) == 9);
  CHECK(astmeta::FindBuiltinShape(astmeta::TypeKind::Float, 64,
                                  astmeta::IntEncoding::Unsigned) == 13);
  CHECK(astmeta::FindBuiltinShape(astmeta::TypeKind::Int, 24,
                                  astmeta::IntEncoding::Signed) ==
        astmeta::kInvalidType);
}

void TestQueries() {
  const Schema schema = MakeSampleSchema();
  CHECK(schema.find("sample_base_t") == astmeta::kFirstUserType);
  CHECK(schema.find("sample_outer_t") == astmeta::kFirstUserType + 1);
  CHECK(schema.find("int32_t") == kInt32);
  CHECK(schema.find("unknown_type") == astmeta::kInvalidType);

  const TypeDef* base = schema.type_def(astmeta::kFirstUserType);
  CHECK(base != nullptr);
  CHECK(base->name == "sample_base_t");
  CHECK(schema.type_def(0) == nullptr);
  CHECK(schema.type_def(999) == nullptr);

  const astmeta::FieldRange range = schema.fields_of(astmeta::kFirstUserType);
  CHECK(range.size() == 8);
  CHECK(range.empty() == false);
  CHECK(schema.fields_of(kInt32).empty());
  CHECK(schema.fields_of(999).empty());

  const Field* bf2 = schema.find_field(astmeta::kFirstUserType, "bf2");
  CHECK(bf2 != nullptr);
  CHECK(bf2 != nullptr && bf2->bit_offset == 121);
  CHECK(bf2 != nullptr && bf2->bit_width == 7);
  CHECK(schema.find_field(astmeta::kFirstUserType, "missing") == nullptr);
}

void TestValidateSample() {
  const Schema schema = MakeSampleSchema();
  const astmeta::Result<void> result = astmeta::Validate(schema);
  CHECK(result.ok());
  if (!result.ok()) std::printf("  validate: %s\n", result.error().ToString().c_str());
}

void ExpectSchemaError(const Schema& schema, const char* expectedText) {
  const astmeta::Result<void> result = astmeta::Validate(schema);
  ++g_checks;
  if (result.ok()) {
    ++g_failures;
    std::printf("FAIL expected validation error containing \"%s\", got ok\n",
                expectedText);
    return;
  }
  if (result.error().code() != astmeta::ErrorCode::InvalidSchema) {
    ++g_failures;
    std::printf("FAIL expected InvalidSchema, got %s\n",
                astmeta::ErrorCodeName(result.error().code()));
    return;
  }
  const std::string text = result.error().ToString();
  if (!Contains(text, expectedText)) {
    ++g_failures;
    std::printf("FAIL expected message containing \"%s\", got: %s\n",
                expectedText, text.c_str());
  }
}

void TestValidateFailures() {
  {
    Schema schema = MakeSampleSchema();
    schema.types[0].align = 4;
    ExpectSchemaError(schema, "alignof");
  }
  {
    Schema schema = MakeSampleSchema();
    schema.types[0].size = 21;  // contains bit-fields: size must equal the member total
    ExpectSchemaError(schema, "member total");
  }
  {
    Schema schema = MakeSampleSchema();
    schema.types.resize(1);              // keep only sample_base_t
    schema.types[0].fields.pop_back();   // drop u8: non-bit-field 15 + bit-field 4 = 19 != 20
    ExpectSchemaError(schema, "member total");
  }
  {
    Schema schema = MakeSampleSchema();
    //shrink the anonymous padding from 19 to 18: span is 31 bits, not a multiple of 32
    schema.fields[schema.types[0].fields[6]].bit_width = 18;
    ExpectSchemaError(schema, "bit-field segment span");
  }
  {
    Schema schema = MakeSampleSchema();
    // push the last bit-field across the unit boundary: bit255 + 5 > 32
    const astmeta::FieldId id = schema.types[0].fields[6];
    schema.fields[id].bit_offset = 255 - 19;
    ExpectSchemaError(schema, "crosses a storage unit");
  }
  {
    Schema schema = MakeSampleSchema();
    schema.types[1].name = "sample_base_t";  // duplicate type name
    ExpectSchemaError(schema, "duplicate type name");
  }
  {
    Schema schema = MakeSampleSchema();
    TypeDef alias;
    alias.name = "bad_alias";
    alias.kind = TypeKind::Typedef;
    alias.alias_of = astmeta::kInvalidType;
    schema.AddType(alias);
    ExpectSchemaError(schema, " cannot be resolved to a basic type");
  }
}

void TestPlainStruct() {
  Schema schema;
  TypeDef def;
  def.name = "plain_t";
  def.kind = TypeKind::Struct;
  def.size = 6;
  def.align = 1;
  schema.AddType(def);
  schema.types[0].fields.push_back(schema.AddField(MakeField("a", kInt32, 0)));
  schema.types[0].fields.push_back(schema.AddField(MakeField("b", 7 /*uint16*/, 4)));
  CHECK(astmeta::Validate(schema).ok());

  Schema bad = schema;
  bad.types[0].size = 8;  // has padding
  ExpectSchemaError(bad, "member total");

  Schema overlap = schema;
  overlap.fields[1].offset = 2;  // overlaps a
  overlap.types[0].size = 6;
  ExpectSchemaError(overlap, "overlap");
}

void TestVersion() {
  CHECK(std::strcmp(ASTMETA_VERSION_STRING, "0.1.0") == 0);
  CHECK(astmeta::kSchemaVersionMajor == 0);
}

void TestStringTable() {
  astmeta::StringTable table;
  CHECK(table.size() == 0);

  const std::uint32_t a = table.Intern("a");
  const std::uint32_t b = table.Intern("b");
  const std::uint32_t aAgain = table.Intern("a");
  CHECK(a == 0);
  CHECK(b == 1);
  CHECK(aAgain == a);
  CHECK(table.size() == 2);
  CHECK(table.At(a) == "a");
  CHECK(table.At(999).empty());

  const std::uint32_t empty = table.Intern("");
  CHECK(empty == 2);
  CHECK(table.At(empty).empty());

  const std::string longText(4096, 'x');
  const std::uint32_t longId = table.Intern(longText);
  CHECK(table.At(longId) == longText);
  CHECK(table.Intern(longText) == longId);

  const std::uint32_t appended = table.Append("a");  // reader does not deduplicate
  CHECK(appended == 4);
  CHECK(table.At(appended) == "a");

  table.clear();
  CHECK(table.size() == 0);
  CHECK(table.At(0).empty());
}

// Expected bytes (261 B) for byte-by-byte comparison.
const char* const kSampleBinHex =
    "41 53 54 4D 00 01 00 20 00 00 00 06 00 00 00 02 "
    "00 00 00 0C 00 00 00 00 00 00 00 00 48 55 E8 DD "
    "00 00 00 4B 0D 0D 73 61 6D 70 6C 65 5F 62 61 73 "
    "65 5F 74 01 61 01 73 03 61 72 72 03 62 66 31 03 "
    "62 66 32 03 62 66 33 02 75 38 0E 73 61 6D 70 6C "
    "65 5F 6F 75 74 65 72 5F 74 03 68 64 72 06 6E 65 "
    "73 74 65 64 08 6E 65 73 74 5F 61 72 72 01 64 "
    "00 00 00 0C 20 00 14 01 08 00 20 08 48 01 04 08 "
    "00 00 00 3B 04 01 08 00 0C 02 04 08 01 03 0C 03 "
    "07 06 01 04 05 04 09 78 01 05 05 09 79 07 05 06 "
    "09 80 01 05 11 09 85 01 13 04 07 05 06 04 09 08 "
    "00 04 0A 20 08 0C 0B 20 28 01 02 04 0C 0D 50 "
    "00 00 00 00 "
    "00 00 00 3F 01 00 00 00 20 16 78 38 36 5F 36 34 "
    "2D 70 63 2D 77 69 6E 64 6F 77 73 2D 6D 73 76 63 "
    "08 00 01 01 04 6D 73 76 63 02 00 00 00 15 07 61 "
    "73 74 6D 65 74 61 05 30 2E 31 2E 30 06 32 30 2E "
    "31 2E 31";

std::vector<std::uint8_t> FromHex(const char* text) {
  std::vector<std::uint8_t> bytes;
  int pending = -1;
  for (const char* p = text; *p != '\0'; ++p) {
    if (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t') continue;
    int digit = -1;
    if (*p >= '0' && *p <= '9') digit = *p - '0';
    if (*p >= 'a' && *p <= 'f') digit = *p - 'a' + 10;
    if (*p >= 'A' && *p <= 'F') digit = *p - 'A' + 10;
    if (digit < 0) continue;
    if (pending < 0) {
      pending = digit;
    } else {
      bytes.push_back(static_cast<std::uint8_t>((pending << 4) | digit));
      pending = -1;
    }
  }
  return bytes;
}

void TestBinGolden() {
  const astmeta::Schema schema = MakeSampleSchema();
  const astmeta::Result<std::vector<std::uint8_t>> encoded =
      astmeta::ToBytes(schema, "bin");
  CHECK(encoded.ok());
  if (!encoded.ok()) {
    std::printf("  ToBytes: %s\n", encoded.error().ToString().c_str());
    return;
  }

  const std::vector<std::uint8_t> expected = FromHex(kSampleBinHex);
  CHECK(expected.size() == 261);
  CHECK(encoded->size() == 261);

  const std::size_t common = std::min(encoded->size(), expected.size());
  std::size_t diff = common;
  for (std::size_t i = 0; i < common; ++i) {
    if ((*encoded)[i] != expected[i]) {
      diff = i;
      break;
    }
  }
  CHECK(diff == common);
  if (diff != common) {
    std::printf("  first diff at %zu: got %02X, want %02X\n", diff,
                (*encoded)[diff], expected[diff]);
    std::printf("  got size %zu, want %zu\n", encoded->size(), expected.size());
  }

  if (encoded->size() == 261) {
    CHECK((*encoded)[28] == 0x48);
    CHECK((*encoded)[29] == 0x55);
    CHECK((*encoded)[30] == 0xE8);
    CHECK((*encoded)[31] == 0xDD);
  }
}

void FixCrc(std::vector<std::uint8_t>* bytes) {
  std::uint32_t crc = astmeta::Crc32(bytes->data(), 28);
  const std::uint8_t zeros[4] = {0, 0, 0, 0};
  crc = astmeta::Crc32(zeros, 4, crc);
  crc = astmeta::Crc32(bytes->data() + 32, bytes->size() - 32, crc);
  (*bytes)[28] = static_cast<std::uint8_t>(crc >> 24);
  (*bytes)[29] = static_cast<std::uint8_t>(crc >> 16);
  (*bytes)[30] = static_cast<std::uint8_t>(crc >> 8);
  (*bytes)[31] = static_cast<std::uint8_t>(crc);
}

void TestBinRoundTrip() {
  const astmeta::Schema schema = MakeSampleSchema();
  const auto encoded = astmeta::ToBytes(schema, "bin");
  CHECK(encoded.ok());
  if (!encoded.ok()) return;
  const std::vector<std::uint8_t>& bytes = *encoded;

  const auto loaded = astmeta::FromBytes(bytes.data(), bytes.size(), "auto");
  CHECK(loaded.ok());
  if (!loaded.ok()) {
    std::printf("  FromBytes: %s\n", loaded.error().ToString().c_str());
    return;
  }
  CHECK(astmeta::Equals(schema, *loaded));
  CHECK(loaded->types.size() == 2);
  CHECK(loaded->fields.size() == 12);
  CHECK(loaded->types[0].fields.size() == 8);
  CHECK(loaded->types[1].fields.size() == 4);
  CHECK(loaded->fields[6].is_padding);
  CHECK(loaded->fields[6].name.empty());
  CHECK(loaded->fields[6].bit_offset == 133);
  CHECK(loaded->fields[6].bit_width == 19);
  CHECK(loaded->fields[3].bit_offset == 120);
  CHECK(loaded->target.triple == "x86_64-pc-windows-msvc");
  CHECK(loaded->target.bitfield_abi == "msvc");
  CHECK(loaded->generator.name == "astmeta");
  CHECK(loaded->generator.clang_version == "20.1.1");

  // Truncation: every prefix length must report Truncated (force bin to bypass detection).
  int badTruncations = 0;
  for (std::size_t length = 0; length < bytes.size(); ++length) {
    const auto cut = astmeta::FromBytes(bytes.data(), length, "bin");
    if (cut.ok() || cut.error().code() != astmeta::ErrorCode::Truncated) {
      ++badTruncations;
    }
  }
  CHECK(badTruncations == 0);

  // CRC mismatch must be rejected (no skip option).
  std::vector<std::uint8_t> tampered = bytes;
  tampered[40] ^= 0xFFu;
  const auto crcBad = astmeta::FromBytes(tampered.data(), tampered.size(), "bin");
  CHECK(!crcBad.ok());
  CHECK(crcBad.error().code() == astmeta::ErrorCode::CrcMismatch);

  // version_major mismatch.
  std::vector<std::uint8_t> wrongMajor = bytes;
  wrongMajor[4] = 3;
  const auto majorBad =
      astmeta::FromBytes(wrongMajor.data(), wrongMajor.size(), "bin");
  CHECK(!majorBad.ok());
  CHECK(majorBad.error().code() == astmeta::ErrorCode::UnsupportedVersion);

  // higher version_minor is accepted.
  std::vector<std::uint8_t> higherMinor = bytes;
  higherMinor[5] = 7;
  FixCrc(&higherMinor);
  const auto minorOk =
      astmeta::FromBytes(higherMinor.data(), higherMinor.size(), "bin");
  CHECK(minorOk.ok());
  CHECK(minorOk.ok() && minorOk->schema_version_minor == 7);

  // bad magic: detection fails (exit code 4).
  std::vector<std::uint8_t> badMagic = bytes;
  badMagic[0] = 'X';
  const auto magicBad =
      astmeta::FromBytes(badMagic.data(), badMagic.size(), "auto");
  CHECK(!magicBad.ok());
  CHECK(magicBad.error().code() == astmeta::ErrorCode::FormatMismatch);

  // v1/legacy (starting with 0xEFEF) is not recognized.
  const std::uint8_t legacy[8] = {0xEF, 0xEF, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00};
  const auto legacyResult = astmeta::FromBytes(legacy, sizeof(legacy), "auto");
  CHECK(!legacyResult.ok());
  CHECK(legacyResult.error().code() == astmeta::ErrorCode::FormatMismatch);
}

void TestJsonRoundTrip() {
  const astmeta::Schema schema = MakeSampleSchema();

  const auto compact = astmeta::ToBytes(schema, "json");
  CHECK(compact.ok());
  if (!compact.ok()) return;
  const auto fromCompact =
      astmeta::FromBytes(compact->data(), compact->size(), "auto");
  CHECK(fromCompact.ok());
  if (fromCompact.ok()) {
    CHECK(astmeta::Equals(schema, *fromCompact));
  } else {
    std::printf("  json load: %s\n", fromCompact.error().ToString().c_str());
  }

  astmeta::FormatOptions pretty;
  pretty.pretty = true;
  const auto prettyBytes = astmeta::ToBytes(schema, "json", pretty);
  CHECK(prettyBytes.ok());
  if (prettyBytes.ok()) {
    const auto fromPretty =
        astmeta::FromBytes(prettyBytes->data(), prettyBytes->size(), "json");
    CHECK(fromPretty.ok());
    if (fromPretty.ok()) CHECK(astmeta::Equals(schema, *fromPretty));
    // pretty output can be auto-detected (schema_version within the first 64 bytes)
    const auto detected = astmeta::FromBytes(prettyBytes->data(),
                                             prettyBytes->size(), "auto");
    CHECK(detected.ok());
  }

  // bin and json must cross-read equal field by field.
  const auto binBytes = astmeta::ToBytes(schema, "bin");
  CHECK(binBytes.ok());
  if (binBytes.ok() && compact.ok()) {
    const auto binLoaded =
        astmeta::FromBytes(binBytes->data(), binBytes->size(), "bin");
    const auto jsonLoaded =
        astmeta::FromBytes(compact->data(), compact->size(), "json");
    CHECK(binLoaded.ok() && jsonLoaded.ok());
    if (binLoaded.ok() && jsonLoaded.ok()) {
      CHECK(astmeta::Equals(*binLoaded, *jsonLoaded));
    }
  }

  // missing format tag -> FormatMismatch; major mismatch -> UnsupportedVersion.
  const char* wrongTag =
      "{\"format\":\"other\",\"schema_version\":{\"major\":2,\"minor\":0},"
      "\"types\":[]}";
  const auto tagResult = astmeta::FromBytes(
      reinterpret_cast<const std::uint8_t*>(wrongTag), std::strlen(wrongTag),
      "json");
  CHECK(!tagResult.ok());
  CHECK(tagResult.error().code() == astmeta::ErrorCode::FormatMismatch);

  const char* wrongMajor =
      "{\"format\":\"astmeta\",\"schema_version\":{\"major\":3,\"minor\":0},"
      "\"types\":[]}";
  const auto majorResult = astmeta::FromBytes(
      reinterpret_cast<const std::uint8_t*>(wrongMajor), std::strlen(wrongMajor),
      "json");
  CHECK(!majorResult.ok());
  CHECK(majorResult.error().code() == astmeta::ErrorCode::UnsupportedVersion);

  const char* malformed = "{\"format\":\"astmeta\",\"schema_version\":";
  const auto malformedResult = astmeta::FromBytes(
      reinterpret_cast<const std::uint8_t*>(malformed), std::strlen(malformed),
      "json");
  CHECK(!malformedResult.ok());
  CHECK(malformedResult.error().code() == astmeta::ErrorCode::Corrupt);
}

void TestFileIo() {
  const astmeta::Schema schema = MakeSampleSchema();
  const std::filesystem::path dir =
      std::filesystem::current_path() / "astmeta-test-artifacts";
  std::error_code dirError;
  std::filesystem::create_directories(dir, dirError);
  CHECK(!dirError);
  const std::filesystem::path binPath = dir / "astmeta_test_sample.bin";
  const std::filesystem::path jsonPath = dir / "astmeta_test_sample.json";

  CHECK(astmeta::Save(schema, binPath).ok());
  CHECK(astmeta::Save(schema, jsonPath).ok());
  if (!astmeta::Save(schema, binPath).ok()) {
    std::printf("  save bin: %s\n",
                astmeta::Save(schema, binPath).error().ToString().c_str());
  }
  if (!astmeta::Save(schema, jsonPath).ok()) {
    std::printf("  save json: %s\n",
                astmeta::Save(schema, jsonPath).error().ToString().c_str());
  }

  const auto binLoaded = astmeta::Load(binPath);
  const auto jsonLoaded = astmeta::Load(jsonPath);
  CHECK(binLoaded.ok());
  CHECK(jsonLoaded.ok());
  if (binLoaded.ok()) CHECK(astmeta::Equals(schema, *binLoaded));
  if (jsonLoaded.ok()) CHECK(astmeta::Equals(schema, *jsonLoaded));
  if (binLoaded.ok() && jsonLoaded.ok()) {
    CHECK(astmeta::Equals(*binLoaded, *jsonLoaded));
  }

  // File size: 261 B.
  std::error_code error;
  const auto binSize = std::filesystem::file_size(binPath, error);
  CHECK(!error && binSize == 261);

  const auto missing = astmeta::Load(dir / "astmeta_not_exists_anywhere.bin");
  CHECK(!missing.ok());
  CHECK(missing.error().code() == astmeta::ErrorCode::Io);

  std::filesystem::remove(binPath, error);
  std::filesystem::remove(jsonPath, error);
  std::filesystem::remove(dir, error);
}

void TestBits() {
  // Example: CD 7F yields a=5 (bit0..2), b=25 (bit3..7).
  std::byte bytes[2] = {std::byte{0xCD}, std::byte{0x7F}};
  CHECK(astmeta::LoadU8(bytes) == 0xCD);
  CHECK(astmeta::LoadBits(bytes, 0, 3) == 5);
  CHECK(astmeta::LoadBits(bytes, 3, 5) == 25);

  // Cross-byte, cross 32-bit boundary, and width 64.
  std::byte buffer[8] = {};
  astmeta::StoreBits(buffer, 4, 16, 0xBEEF);
  CHECK(astmeta::LoadBits(buffer, 4, 16) == 0xBEEF);
  astmeta::StoreBits(buffer, 20, 40, 0x123456789Aull);
  CHECK(astmeta::LoadBits(buffer, 20, 40) == 0x123456789Aull);
  astmeta::StoreBits(buffer, 0, 64, 0xFEDCBA9876543210ull);
  CHECK(astmeta::LoadBits(buffer, 0, 64) == 0xFEDCBA9876543210ull);

  // Multi-byte scalars are assembled with the compile-time byte order: 34 12 -> 0x1234.
  std::byte little[2] = {std::byte{0x34}, std::byte{0x12}};
  CHECK(astmeta::LoadScalar(little, 2) == 0x1234);
  std::byte stored[4] = {};
  astmeta::StoreScalar(stored, 4, 0xDEADBEEFu);
  CHECK(astmeta::LoadScalar(stored, 4) == 0xDEADBEEFu);
  if (astmeta::kPayloadBigEndian) {
    CHECK(astmeta::LoadScalar(little, 2) == 0x3412);
  } else {
    CHECK(astmeta::LoadScalar(little, 2) == 0x1234);
  }

  // Sign extension.
  CHECK(astmeta::SignExtend(0b111u, 3) == -1);
  CHECK(astmeta::SignExtend(0x7Fu, 7) == -1);
  CHECK(astmeta::SignExtend(0x80u, 8) == -128);
  CHECK(astmeta::SignExtend(0x3FFFu, 15) == 16383);
  CHECK(astmeta::SignExtend(0u, 0) == 0);
  CHECK(astmeta::SignExtend(0xFFFFFFFFu, 32) == -1);
  CHECK(astmeta::SignExtend(0x8000000000000000ull, 64) ==
        std::numeric_limits<std::int64_t>::min());
}

void TestReflector() {
  const astmeta::Schema schema = MakeSampleSchema();
  astmeta::Reflector reflector(schema, "sample_outer_t");
  CHECK(reflector.valid());
  CHECK(!astmeta::Reflector(schema, "missing_type").valid());

  std::vector<std::byte> storage(72);
  const astmeta::ByteRange range{storage.data(), storage.size()};

  CHECK(reflector.Set(range, "hdr", astmeta::FieldValue::FromSigned(-123456)).ok());
  CHECK(reflector.Set(range, "nested.a", astmeta::FieldValue::FromSigned(-5)).ok());
  CHECK(reflector
            .Set(range, "nested.bf2", astmeta::FieldValue::FromUnsigned(0x2A))
            .ok());
  CHECK(reflector
            .Set(range, "nest_arr[0].u8",
                 astmeta::FieldValue::FromUnsigned(0x99))
            .ok());
  CHECK(reflector
            .Set(range, "nest_arr[1].s[2]", astmeta::FieldValue::FromSigned(-7))
            .ok());
  CHECK(reflector.Set(range, "d", astmeta::FieldValue::FromFloat(3.5)).ok());

  const auto hdr = reflector.GetAs<std::int32_t>(range, "hdr");
  CHECK(hdr.ok() && *hdr == -123456);
  const auto nestedA = reflector.GetAs<std::int32_t>(range, "nested.a");
  CHECK(nestedA.ok() && *nestedA == -5);
  const auto bf2 = reflector.GetAs<std::uint32_t>(range, "nested.bf2");
  CHECK(bf2.ok() && *bf2 == 0x2A);
  const auto u8 = reflector.GetAs<std::uint8_t>(range, "nest_arr[0].u8");
  CHECK(u8.ok() && *u8 == 0x99);
  const auto s2 = reflector.GetAs<std::int32_t>(range, "nest_arr[1].s[2]");
  CHECK(s2.ok() && *s2 == -7);
  const auto d = reflector.GetAs<double>(range, "d");
  CHECK(d.ok() && *d == 3.5);

  // Out-of-bounds and invalid paths.
  const astmeta::ByteRange tooSmall{storage.data(), 8};
  CHECK(!reflector.Get(tooSmall, "d").ok());
  CHECK(!reflector.Get(range, "nope").ok());
  CHECK(!reflector.Get(range, "nested").ok());
  CHECK(!reflector.Get(range, "nest_arr.a").ok());
  CHECK(!reflector.Get(range, "").ok());
  CHECK(!reflector.Get(range, "nested.bf2.x").ok());

  // All() skips anonymous padding, arrays, and records.
  astmeta::Reflector baseReflector(schema, "sample_base_t");
  const auto all = baseReflector.All(range);
  CHECK(all.ok());
  if (all.ok()) {
    CHECK(all->size() == 5);  // a, bf1, bf2, bf3, u8
    bool sawPadding = false;
    bool sawA = false;
    for (const auto& entry : *all) {
      if (entry.first.empty()) sawPadding = true;
      if (entry.first == "a") sawA = true;
    }
    CHECK(!sawPadding);
    CHECK(sawA);
  }

  // Signed bit-field: 3 bits of all ones reads -1.
  astmeta::Schema signedSchema;
  astmeta::TypeDef def;
  def.name = "signed_bf_t";
  def.kind = astmeta::TypeKind::Struct;
  def.size = 1;
  def.align = 1;
  signedSchema.AddType(def);
  astmeta::Field signedField = MakeBitfield("sb", kInt8, 0, 3);
  astmeta::Field paddingField = MakeBitfield("", kInt8, 3, 5, true);
  signedSchema.types[0].fields.push_back(signedSchema.AddField(signedField));
  signedSchema.types[0].fields.push_back(signedSchema.AddField(paddingField));
  CHECK(astmeta::Validate(signedSchema).ok());
  astmeta::Reflector signedReflector(signedSchema, "signed_bf_t");
  std::vector<std::byte> one(1);
  const astmeta::ByteRange signedRange{one.data(), one.size()};
  CHECK(signedReflector
            .Set(signedRange, "sb", astmeta::FieldValue::FromUnsigned(0b111u))
            .ok());
  const auto signedValue = signedReflector.GetAs<std::int32_t>(signedRange, "sb");
  CHECK(signedValue.ok() && *signedValue == -1);
}

void WriteText(const std::filesystem::path& path, const std::string& text) {
  std::ofstream output(path, std::ios::binary | std::ios::trunc);
  output << text;
}

void TestDiagnostics() {
  astmeta::Diagnostic diagnostic;
  diagnostic.severity = astmeta::Severity::Error;
  diagnostic.message = "crosses a storage unit boundary";
  diagnostic.loc = {"D:/x.h", 12, 3};

  const std::string text = astmeta::FormatDiagnostic(diagnostic);
  CHECK(Contains(text, "D:/x.h:12:3: error: crosses a storage unit boundary"));
  CHECK(text.find('[') == std::string::npos);
  CHECK(diagnostic.IsError());
  CHECK(std::string(astmeta::SeverityName(astmeta::Severity::Warning)) ==
        "warning");

  diagnostic.loc = {};
  CHECK(astmeta::FormatDiagnostic(diagnostic) == "error: crosses a storage unit boundary");

  astmeta::Diagnostic warning;
  warning.severity = astmeta::Severity::Warning;
  warning.message = "empty struct";
  CHECK(!warning.IsError());
  CHECK(astmeta::FormatDiagnostic(warning) == "warning: empty struct");
}

void TestPackScan() {
  const std::filesystem::path dir =
      std::filesystem::current_path() / "astmeta-test-artifacts" / "pack";
  std::error_code error;
  std::filesystem::create_directories(dir, error);
  CHECK(!error);

  WriteText(dir / "ok.h",
            "#pragma once\n"
            "#pragma pack(push, 1)\n"
            "struct A { int a; };\n"
            "#pragma pack(pop)\n");
  WriteText(dir / "bad.h",
            "#pragma pack(1)\n"
            "int x;\n"
            "#pragma pack ( 2 )\n"
            "int y;\n"
            "#pragma pack(push, 8)\n"
            "#include \"ok.h\"\n"
            "#pragma pack(4)\n");

  const std::vector<astmeta::PackPragma> violations =
      astmeta::ScanPackPragmas({dir / "bad.h"}, {dir});
  CHECK(violations.size() == 3);
  if (violations.size() == 3) {
    CHECK(violations[0].loc.line == 3);
    CHECK(violations[0].loc.column == 1);
    CHECK(violations[1].loc.line == 5);
    CHECK(violations[2].loc.line == 7);
    CHECK(Contains(violations[0].text, "pack ( 2 )"));
  }
  // ok.h only contains pack(1) and must not be reported.
  bool sawOk = false;
  for (const astmeta::PackPragma& violation : violations) {
    if (violation.loc.file.find("ok.h") != std::string::npos) sawOk = true;
  }
  CHECK(!sawOk);

  // Missing files must not crash or report errors.
  CHECK(astmeta::ScanPackPragmas({dir / "missing.h"}, {}).empty());

  std::filesystem::remove_all(dir, error);
}

void TestScopeFilter() {
  astmeta::ScopeFilterOptions options;
  astmeta::ScopeFilter defaultFilter(options);
  CHECK(defaultFilter.Accept("D:/proj/a.h", false));
  CHECK(!defaultFilter.Accept("C:/clang/stdint.h", true));
  CHECK(!defaultFilter.Accept("", false));

  options.includeSystemHeaders = true;
  astmeta::ScopeFilter allFilter(options);
  CHECK(allFilter.Accept("C:/clang/stdint.h", true));

  options.includeFilter = "D:/proj/*.h";
  astmeta::ScopeFilter globFilter(options);
  CHECK(globFilter.hasIncludeFilter());
  CHECK(globFilter.Accept("D:\\proj\\a.h", false));   // separator normalization
  CHECK(!globFilter.Accept("D:/other/a.h", false));

  CHECK(astmeta::GlobMatch("*.h", "D:/deep/x.h"));
  CHECK(astmeta::GlobMatch("D:/proj/?.h", "D:/proj/a.h"));
  CHECK(!astmeta::GlobMatch("D:/proj/?.h", "D:/proj/ab.h"));
  CHECK(astmeta::NormalizePathForGlob("a\\b\\c.h") == "a/b/c.h");
}

void TestResourceDir() {
  CHECK(!astmeta::ClangVersionMajor().empty());
  const std::filesystem::path executable = astmeta::ExecutablePath();
  CHECK(!executable.empty());

  const auto resolved = astmeta::ResolveResourceDir("", executable);
  CHECK(resolved.ok());
  if (resolved.ok()) {
    CHECK(std::filesystem::exists(*resolved / "include"));
    CHECK(std::filesystem::exists(*resolved / "include" / "stdint.h"));
  } else {
    std::printf("  resource dir: %s\n", resolved.error().ToString().c_str());
  }

  const auto missing =
      astmeta::ResolveResourceDir("D:/no/such/resource/dir", executable);
  CHECK(!missing.ok());
  CHECK(missing.error().code() == astmeta::ErrorCode::Usage);

  if (resolved.ok()) {
    const auto explicitDir =
        astmeta::ResolveResourceDir(resolved->string(), executable);
    CHECK(explicitDir.ok());
  }
}

astmeta::clang::AnalyzerOptions CaseOptions(const char* name) {
  astmeta::clang::AnalyzerOptions options;
  options.files = {std::filesystem::path(ASTMETA_TEST_CASES_DIR) / name};
  return options;
}

void ExpectAnalyzeError(const char* file, const char* expectedText) {
  ++g_checks;
  const auto result = astmeta::clang::Analyze(CaseOptions(file));
  if (!result.ok()) {
    ++g_failures;
    std::printf("FAIL analyze %s: %s\n", file, result.error().ToString().c_str());
    return;
  }
  if (!astmeta::clang::HasErrors(result->diagnostics)) {
    ++g_failures;
    std::printf("FAIL analyze %s: expected an error, but analysis passed\n", file);
    return;
  }
  const std::string text =
      astmeta::FormatDiagnostic(result->diagnostics.front());
  if (expectedText != nullptr && *expectedText != '\0' &&
      !Contains(text, expectedText)) {
    ++g_failures;
    std::printf("FAIL analyze %s: expected message to contain \"%s\", got: %s\n", file,
                expectedText, text.c_str());
  }
}

void TestAnalyzerSample() {
  const auto result = astmeta::clang::Analyze(CaseOptions("sample.h"));
  CHECK(result.ok());
  if (!result.ok()) {
    std::printf("  analyze: %s\n", result.error().ToString().c_str());
    return;
  }
  CHECK(!astmeta::clang::HasErrors(result->diagnostics));
  const astmeta::Schema& schema = result->schema;
  CHECK(schema.types.size() == 2);
  CHECK(schema.fields.size() == 12);
  if (schema.types.size() == 2) {
    CHECK(schema.types[0].name == "sample_base_t");
    CHECK(schema.types[1].name == "sample_outer_t");
    CHECK(schema.types[0].size == 20);
    CHECK(schema.types[1].size == 72);
    CHECK(schema.types[0].align == 1);
  }
  if (schema.fields.size() == 12) {
    CHECK(schema.fields[3].bit_offset == 120);
    CHECK(schema.fields[3].bit_width == 1);
    CHECK(schema.fields[6].is_padding);
    CHECK(schema.fields[6].name.empty());
    CHECK(schema.fields[6].bit_offset == 133);
    CHECK(schema.fields[7].offset == 19);
  }
  CHECK(schema.target.triple == "x86_64-pc-windows-msvc");
  CHECK(schema.generator.clang_version == result->clangVersion);
  CHECK(!schema.generator.clang_version.empty());

  // Analysis matches the golden model and bin output is still 261 bytes with the same CRC.
  CHECK(astmeta::Equals(schema, MakeSampleSchema()));
  const auto bin = astmeta::ToBytes(schema, "bin");
  CHECK(bin.ok());
  if (bin.ok()) {
    CHECK(bin->size() == 261);
    if (bin->size() == 261) {
      CHECK((*bin)[28] == 0x48);
      CHECK((*bin)[31] == 0xDD);
    }
  }
  const auto validated = schema.validate();
  CHECK(validated.ok());
  if (!validated.ok()) {
    std::printf("  validate: %s\n", validated.error().ToString().c_str());
  }
}

void TestAnalyzerBitfield() {
  const auto result = astmeta::clang::Analyze(CaseOptions("bitfield.h"));
  CHECK(result.ok());
  if (!result.ok()) return;
  CHECK(!astmeta::clang::HasErrors(result->diagnostics));
  const astmeta::Schema& schema = result->schema;
  CHECK(schema.types.size() == 1);
  CHECK(schema.fields.size() == 5);
  if (schema.types.size() == 1) CHECK(schema.types[0].size == 5);
  if (schema.fields.size() == 5) {
    CHECK(schema.fields[0].bit_offset == 0 && schema.fields[0].bit_width == 1);
    CHECK(schema.fields[1].bit_offset == 1 && schema.fields[1].bit_width == 7);
    CHECK(schema.fields[2].bit_offset == 8 && schema.fields[2].bit_width == 5);
    CHECK(schema.fields[3].is_padding);
    CHECK(schema.fields[3].bit_offset == 13 && schema.fields[3].bit_width == 11);
    CHECK(schema.fields[4].bit_offset == 24 && schema.fields[4].bit_width == 16);
  }
  CHECK(schema.validate().ok());
}

void TestAnalyzerNested() {
  const auto result = astmeta::clang::Analyze(CaseOptions("nested.h"));
  CHECK(result.ok());
  if (!result.ok()) return;
  const astmeta::Schema& schema = result->schema;
  CHECK(schema.types.size() == 2);
  if (schema.types.size() == 2) {
    CHECK(schema.types[1].name == "nested_t");
    CHECK(schema.types[1].size == 13);
    const astmeta::Field* children = schema.find_field(astmeta::kFirstUserType + 1, "children");
    CHECK(children != nullptr);
    if (children != nullptr) {
      CHECK(children->type == astmeta::kFirstUserType);
      CHECK(children->array_dims.size() == 1 && children->array_dims[0] == 3);
    }
  }
  CHECK(schema.validate().ok());
}

void TestAnalyzerLongTypes() {
  const auto result = astmeta::clang::Analyze(CaseOptions("long_types.h"));
  CHECK(result.ok());
  if (!result.ok()) return;
  const astmeta::Schema& schema = result->schema;
  CHECK(schema.types.size() == 1);
  CHECK(schema.fields.size() == 3);
  if (schema.types.size() == 1) CHECK(schema.types[0].size == 16);
  if (schema.fields.size() == 3) {
    CHECK(schema.fields[0].type == 8);   // long -> int32_t
    CHECK(schema.fields[1].type == 9);   // unsigned long -> uint32_t
    CHECK(schema.fields[2].type == 10);  // long long -> int64_t
  }
  CHECK(schema.validate().ok());
}

void TestAnalyzerTypedefChain() {
  const auto result = astmeta::clang::Analyze(CaseOptions("typedef_chain.h"));
  CHECK(result.ok());
  if (!result.ok()) return;
  const astmeta::Schema& schema = result->schema;
  CHECK(schema.types.size() >= 3);
  CHECK(schema.validate().ok());
  const auto validated = schema.validate();
  if (!validated.ok()) {
    std::printf("  typedef chain: %s\n", validated.error().ToString().c_str());
  }
}

void TestAnalyzerInclude() {
  astmeta::clang::AnalyzerOptions options = CaseOptions("include_test.h");
  options.includes = {std::filesystem::path(ASTMETA_TEST_CASES_DIR)};
  const auto result = astmeta::clang::Analyze(options);
  CHECK(result.ok());
  if (!result.ok()) return;
  CHECK(!astmeta::clang::HasErrors(result->diagnostics));
  CHECK(result->schema.types.size() == 2);
  if (result->schema.types.size() == 2) {
    CHECK(result->schema.types[1].name == "include_test_t");
    CHECK(result->schema.types[1].size == 2);
  }
}

void TestAnalyzerAnchor() {
  astmeta::clang::AnalyzerOptions options = CaseOptions("anchor.h");
  options.anchor = "anchor_skip_t";
  const auto result = astmeta::clang::Analyze(options);
  CHECK(result.ok());
  if (!result.ok()) return;
  CHECK(result->schema.types.size() == 1);
  if (result->schema.types.size() == 1) {
    CHECK(result->schema.types[0].name == "anchor_keep_t");
  }
}

void TestAnalyzerFailures() {
  ExpectAnalyzeError("bf_zero.h", "zero-width bit-field");
  ExpectAnalyzeError("bf_half.h", "bit-field segment span");
  ExpectAnalyzeError("bf_mixed.h", "bit-field");
  ExpectAnalyzeError("pack2.h", "pack");
  ExpectAnalyzeError("union_member.h", "union");
  ExpectAnalyzeError("enum_member.h", "enum");
  ExpectAnalyzeError("incomplete.h", "");
}

void TestAnalyzerOptions() {
  CHECK(astmeta::clang::IsSupportedTarget("x86_64-pc-windows-msvc"));
  CHECK(astmeta::clang::IsSupportedTarget("i686-pc-windows-msvc"));
  CHECK(!astmeta::clang::IsSupportedTarget("arm64-apple-darwin"));
  CHECK(astmeta::clang::SupportedTargets().size() == 2);

  astmeta::clang::AnalyzerOptions badTarget = CaseOptions("sample.h");
  badTarget.target = "arm64-apple-darwin";
  const auto badTargetResult = astmeta::clang::Analyze(badTarget);
  CHECK(!badTargetResult.ok());
  CHECK(badTargetResult.error().code() == astmeta::ErrorCode::Usage);

  astmeta::clang::AnalyzerOptions empty;
  const auto emptyResult = astmeta::clang::Analyze(empty);
  CHECK(!emptyResult.ok());
  CHECK(emptyResult.error().code() == astmeta::ErrorCode::Usage);

  astmeta::clang::AnalyzerOptions missing = CaseOptions("no_such_file.h");
  const auto missingResult = astmeta::clang::Analyze(missing);
  const bool failed = !missingResult.ok() ||
                      astmeta::clang::HasErrors(missingResult->diagnostics);
  CHECK(failed);
}

void TestCHeaderOutput() {
  const astmeta::Schema schema = MakeSampleSchema();
  const auto encoded = astmeta::ToBytes(schema, "c-header");
  CHECK(encoded.ok());
  if (!encoded.ok()) return;
  const std::string header(reinterpret_cast<const char*>(encoded->data()),
                           encoded->size());

  CHECK(Contains(header, "ASTMETA_GENERATED"));
  CHECK(Contains(header, "#ifndef ASTMETA_GENERATED_"));
  CHECK(Contains(header, "SAMPLE_BASE_T_SIZE 20"));
  CHECK(Contains(header, "SAMPLE_OUTER_T_SIZE 72"));
  CHECK(Contains(header, "#define SAMPLE_BASE_T_A(p)"));
  CHECK(Contains(header, "#define SAMPLE_BASE_T_BF2(p)"));
  CHECK(Contains(header, "ASTMETA_PAYLOAD_BYTE_ORDER"));
  // Floats use static inline + memcpy (avoids alignment/strict-aliasing issues).
  CHECK(Contains(header, "static inline double sample_outer_t_d"));
  CHECK(Contains(header, "memcpy"));
  // no native cast macros are generated.
  CHECK(header.find("*(uint32_t*)") == std::string::npos);
  CHECK(header.find("*(int32_t*)") == std::string::npos);
  CHECK(header.find("*((uint32_t*)") == std::string::npos);
}

void TestCsvOutput() {
  const astmeta::Schema schema = MakeSampleSchema();
  const auto encoded = astmeta::ToBytes(schema, "csv");
  CHECK(encoded.ok());
  if (!encoded.ok()) return;
  const std::string csv(reinterpret_cast<const char*>(encoded->data()),
                        encoded->size());

  CHECK(csv.rfind(
            "type,field,type_name,offset,size,bit_offset,bit_width,dims,signed\n",
            0) == 0);
  CHECK(Contains(csv, "sample_base_t,a,int32_t,0,4,,,,"));
  CHECK(Contains(csv, "sample_base_t,bf2,uint32_t,,4,121,7,,0"));
  CHECK(Contains(csv, "sample_base_t,s,int8_t,4,1,,,3,1"));
}

void TestAnalyzerWarning() {
  const auto result = astmeta::clang::Analyze(CaseOptions("empty.h"));
  CHECK(result.ok());
  if (!result.ok()) return;
  CHECK(!astmeta::clang::HasErrors(result->diagnostics));
  CHECK(result->diagnostics.size() == 1);
  if (!result->diagnostics.empty()) {
    const astmeta::Diagnostic& diagnostic = result->diagnostics.front();
    CHECK(diagnostic.severity == astmeta::Severity::Warning);
    CHECK(Contains(diagnostic.message, "empty struct"));
    CHECK(!diagnostic.IsError());
  }
}

void TestFuzzCorrupt() {
  const astmeta::Schema schema = MakeSampleSchema();
  const auto encoded = astmeta::ToBytes(schema, "bin");
  CHECK(encoded.ok());
  if (!encoded.ok()) return;
  const std::vector<std::uint8_t> baseline = *encoded;

  std::uint32_t state = 12345u;
  const auto nextRandom = [&state]() {
    state = state * 1664525u + 1013904223u;
    return state;
  };

  // Random tampering: CRC must mismatch; reject without crashing.
  int unexpectedOk = 0;
  for (int round = 0; round < 500; ++round) {
    std::vector<std::uint8_t> mutated = baseline;
    const int flips = 1 + static_cast<int>(nextRandom() % 4);
    for (int flip = 0; flip < flips; ++flip) {
      const std::size_t index = nextRandom() % mutated.size();
      mutated[index] ^= static_cast<std::uint8_t>(1u << (nextRandom() % 8));
    }
    const auto result = astmeta::FromBytes(mutated.data(), mutated.size(), "bin");
    if (result.ok()) ++unexpectedOk;
  }
  CHECK(unexpectedOk == 0);

  // Random garbage at all lengths: must not crash and must not be accepted.
  int garbageOk = 0;
  for (std::size_t length = 0; length <= 96; ++length) {
    std::vector<std::uint8_t> garbage(length);
    for (std::size_t i = 0; i < length; ++i) {
      garbage[i] = static_cast<std::uint8_t>(nextRandom());
    }
    const auto result = astmeta::FromBytes(garbage.data(), garbage.size(), "auto");
    if (result.ok()) ++garbageOk;
  }
  CHECK(garbageOk == 0);

  // Random JSON text: only require no crash (some mutations stay valid JSON).
  const auto json = astmeta::ToBytes(schema, "json");
  CHECK(json.ok());
  if (json.ok()) {
    for (int round = 0; round < 200; ++round) {
      std::vector<std::uint8_t> mutated = *json;
      const std::size_t index = nextRandom() % mutated.size();
      mutated[index] = static_cast<std::uint8_t>(nextRandom());
      const auto result =
          astmeta::FromBytes(mutated.data(), mutated.size(), "json");
      (void)result;  // crash means failure
    }
    CHECK(true);
  }
}

void TestJsonTreeAndSort() {
  const astmeta::Schema schema = MakeSampleSchema();

  astmeta::FormatOptions treeOptions;
  treeOptions.profile = "tree";
  const auto tree = astmeta::ToBytes(schema, "json", treeOptions);
  CHECK(tree.ok());
  if (tree.ok()) {
    const std::string text(reinterpret_cast<const char*>(tree->data()),
                           tree->size());
    CHECK(Contains(text, "\"profile\": \"tree\""));
    CHECK(Contains(text, "\"_padding_0\""));
    CHECK(Contains(text, "\"nested\""));
    CHECK(Contains(text, "\"recursive\"") == false);
    // Nested records expand another fields level in tree view
    const std::size_t firstFields = text.find("\"fields\"");
    const std::size_t secondFields =
        firstFields == std::string::npos ? firstFields : text.find("\"fields\"", firstFields + 1);
    CHECK(secondFields != std::string::npos);
  }

  astmeta::FormatOptions msbOptions;
  msbOptions.profile = "tree";
  msbOptions.dump_bits_msb = true;
  const auto msb = astmeta::ToBytes(schema, "json", msbOptions);
  CHECK(msb.ok());
  if (msb.ok()) {
    const std::string text(reinterpret_cast<const char*>(msb->data()), msb->size());
    CHECK(Contains(text, "\"msb_offset\""));
  }

  // stable_order: sort fields by name with padding last; output still reads back.
  astmeta::FormatOptions sortedOptions;
  sortedOptions.stable_order = true;
  const auto sorted = astmeta::ToBytes(schema, "json", sortedOptions);
  CHECK(sorted.ok());
  if (!sorted.ok()) return;
  const auto reloaded =
      astmeta::FromBytes(sorted->data(), sorted->size(), "json");
  CHECK(reloaded.ok());
  if (!reloaded.ok()) return;
  const astmeta::FieldRange base = reloaded->fields_of(astmeta::kFirstUserType);
  CHECK(base.size() == 8);
  if (base.size() == 8) {
    CHECK(base.begin()->name == "a");
    CHECK((base.begin() + 1)->name == "arr");
    CHECK((base.end() - 1)->name.empty());  // anonymous padding last
  }
}

void TestPayloadJson() {
  const astmeta::Schema schema = MakeSampleSchema();
  std::vector<std::byte> storage(72);
  const astmeta::ByteRange buffer{storage.data(), storage.size()};

  astmeta::Reflector reflector(schema, "sample_outer_t");
  CHECK(reflector.Set(buffer, "hdr", astmeta::FieldValue::FromSigned(7)).ok());
  CHECK(reflector.Set(buffer, "nested.a", astmeta::FieldValue::FromSigned(42)).ok());
  CHECK(reflector
            .Set(buffer, "nest_arr[0].u8",
                 astmeta::FieldValue::FromUnsigned(0x5A))
            .ok());
  CHECK(reflector.Set(buffer, "d", astmeta::FieldValue::FromFloat(2.5)).ok());
  CHECK(reflector
            .Set(buffer, "nested.s[0]", astmeta::FieldValue::FromSigned('H'))
            .ok());
  CHECK(reflector
            .Set(buffer, "nested.s[1]", astmeta::FieldValue::FromSigned('i'))
            .ok());

  astmeta::PayloadJsonOptions options;
  options.pretty = false;
  const auto json =
      astmeta::PayloadToJson(schema, buffer, "sample_outer_t", options);
  CHECK(json.ok());
  if (!json.ok()) {
    std::printf("  payload json: %s\n", json.error().ToString().c_str());
    return;
  }
  CHECK(Contains(*json, "\"type\":\"sample_outer_t\""));
  CHECK(Contains(*json, "\"size\":72"));
  CHECK(Contains(*json, "\"hdr\":7"));
  CHECK(Contains(*json, "\"a\":42"));
  CHECK(Contains(*json, "\"u8\":90"));
  CHECK(Contains(*json, "\"d\":2.5"));
  CHECK(Contains(*json, "\"nest_arr\":["));
  CHECK(!Contains(*json, "_padding"));

  astmeta::PayloadJsonOptions stringOptions;
  stringOptions.pretty = false;
  stringOptions.char_arrays_as_strings = true;
  const auto namedJson =
      astmeta::PayloadToJson(schema, buffer, "sample_outer_t", stringOptions);
  CHECK(namedJson.ok());
  if (namedJson.ok()) {
    CHECK(Contains(*namedJson, "\"s\":\"Hi\""));
  }

  astmeta::PayloadJsonOptions pathOptions;
  pathOptions.pretty = false;
  pathOptions.string_paths = {"nested.s"};
  const auto pathJson =
      astmeta::PayloadToJson(schema, buffer, "sample_outer_t", pathOptions);
  CHECK(pathJson.ok());
  if (pathJson.ok()) {
    CHECK(Contains(*pathJson, "\"s\":\"Hi\""));
  }

  astmeta::PayloadJsonOptions bareOptions;
  bareOptions.pretty = false;
  bareOptions.string_paths = {"s"};
  const auto bareJson =
      astmeta::PayloadToJson(schema, buffer, "sample_outer_t", bareOptions);
  CHECK(bareJson.ok());
  if (bareJson.ok()) {
    CHECK(Contains(*bareJson, "\"s\":\"Hi\""));
  }

  const astmeta::ByteRange truncated{storage.data(), 8};
  const auto shortJson =
      astmeta::PayloadToJson(schema, truncated, "sample_outer_t", options);
  CHECK(!shortJson.ok());
  CHECK(shortJson.error().code() == astmeta::ErrorCode::Truncated);

  const auto missingType =
      astmeta::PayloadToJson(schema, buffer, "no_such_type", options);
  CHECK(!missingType.ok());
  CHECK(missingType.error().code() == astmeta::ErrorCode::InvalidModel);
}

void TestDetect() {
  const auto bytes = [](const char* text) {
    return reinterpret_cast<const std::uint8_t*>(text);
  };

  const char* bin = "ASTM\x02\x00\x00\x20";
  CHECK(astmeta::SniffBin(bytes(bin), 6));
  CHECK(!astmeta::SniffBin(bytes("AST"), 3));
  CHECK(!astmeta::SniffBin(bytes("ATSM"), 4));

  const char* json = "  {\n \"format\": \"astmeta\", \"schema_version\": 2 }";
  CHECK(astmeta::SniffJson(bytes(json), std::strlen(json)));
  CHECK(!astmeta::SniffJson(bytes("[1,2,3]"), 7));
  const char* jsonNoVersion = "{ \"format\": \"astmeta\" }";
  CHECK(!astmeta::SniffJson(bytes(jsonNoVersion), std::strlen(jsonNoVersion)));

  const char* csv = "type,field,type_name,offset\nsample,a,int32_t,0\n";
  CHECK(astmeta::SniffCsv(bytes(csv), std::strlen(csv)));
  CHECK(!astmeta::SniffCsv(bytes("hello,world\n"), 12));

  const char* header = "/* ASTMETA_GENERATED -- do not edit */\n";
  CHECK(astmeta::SniffCHeader(bytes(header), std::strlen(header)));
  CHECK(!astmeta::SniffCHeader(bytes("/* other */\n"), 11));
}

}  // namespace

int main() {
  TestVersion();
  TestBuiltins();
  TestQueries();
  TestValidateSample();
  TestValidateFailures();
  TestPlainStruct();
  TestStringTable();
  TestBinGolden();
  TestBinRoundTrip();
  TestJsonRoundTrip();
  TestFileIo();
  TestBits();
  TestReflector();
  TestDiagnostics();
  TestPackScan();
  TestScopeFilter();
  TestResourceDir();
  TestAnalyzerSample();
  TestAnalyzerBitfield();
  TestAnalyzerNested();
  TestAnalyzerLongTypes();
  TestAnalyzerTypedefChain();
  TestAnalyzerInclude();
  TestAnalyzerAnchor();
  TestAnalyzerFailures();
  TestAnalyzerOptions();
  TestAnalyzerWarning();
  TestFuzzCorrupt();
  TestJsonTreeAndSort();
  TestPayloadJson();
  TestCHeaderOutput();
  TestCsvOutput();
  TestDetect();

  std::printf("%d checks, %d failures\n", g_checks, g_failures);
  return g_failures == 0 ? 0 : 1;
}
