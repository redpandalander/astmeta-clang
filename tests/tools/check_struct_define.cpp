// Verify the test payload: load the schema file, read fields by path with
// Reflector, and compare them against the expected values.
// Usage: check_struct_define <meta.bin> <payload.bin> [type]
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "astmeta/format.hpp"
#include "astmeta/reflect.hpp"

namespace {

int g_checks = 0;
int g_failures = 0;

void Check(bool ok, const std::string& what) {
  ++g_checks;
  if (!ok) {
    ++g_failures;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

template <typename T>
void Expect(astmeta::Reflector& reflector, astmeta::ByteRange buffer,
            const std::string& path, T expected) {
  const auto value = reflector.GetAs<T>(buffer, path);
  if (!value) {
    Check(false, path + " read failed: " + value.error().ToString());
    return;
  }
  Check(*value == expected, path + " expected " + std::to_string(expected) +
                                ", actual " + std::to_string(*value));
}

std::string ReadString(astmeta::Reflector& reflector, astmeta::ByteRange buffer,
                       const std::string& fieldPath) {
  std::string text;
  for (std::uint32_t index = 0; index < 255; ++index) {
    const auto value =
        reflector.GetAs<std::int32_t>(buffer, fieldPath + "[" +
                                                  std::to_string(index) + "]");
    if (!value) {
      Check(false, fieldPath + " read failed: " + value.error().ToString());
      return text;
    }
    const auto ch = static_cast<char>(*value);
    if (ch == '\0') break;
    text.push_back(ch);
  }
  return text;
}

void ExpectString(astmeta::Reflector& reflector, astmeta::ByteRange buffer,
                  const std::string& path, const std::string& expected) {
  const std::string actual = ReadString(reflector, buffer, path);
  Check(actual == expected,
        path + " expected \"" + expected + "\", actual \"" + actual + "\"");
}

int Run(const char* metaPath, const char* dataPath, const char* typeName) {
  const auto schema = astmeta::Load(metaPath);
  if (!schema.ok()) {
    std::fprintf(stderr, "failed to load schema file: %s\n",
                 schema.error().ToString().c_str());
    return 2;
  }

  std::ifstream input(dataPath, std::ios::binary);
  if (!input.is_open()) {
    std::fprintf(stderr, "cannot open data file: %s\n", dataPath);
    return 2;
  }
  std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(input)),
                                  std::istreambuf_iterator<char>());
  if (bytes.empty()) {
    std::fprintf(stderr, "data file is empty: %s\n", dataPath);
    return 2;
  }

  astmeta::Reflector reflector(*schema, typeName);
  if (!reflector.valid()) {
    std::fprintf(stderr, "schema file has no type %s\n", typeName);
    return 3;
  }
  const astmeta::ByteRange buffer{
      reinterpret_cast<const std::byte*>(bytes.data()), bytes.size()};

  Expect<std::int64_t>(reflector, buffer, "class_number", 20240001);
  Expect<std::int64_t>(reflector, buffer, "student_count", 3);

  // head teacher
  Expect<std::int64_t>(reflector, buffer, "class_teacher.person_type", 2);
  Expect<std::int64_t>(reflector, buffer, "class_teacher.person_number", 1001);
  ExpectString(reflector, buffer, "class_teacher.person_name", "teacher_zhang");
  Expect<std::int64_t>(reflector, buffer, "class_teacher.sex", 1);
  Expect<std::int64_t>(reflector, buffer, "class_teacher.age", 45);

  // first 3 students
  const char* names[] = {"alice", "bob", "carol"};
  const std::int64_t numbers[] = {20240001, 20240002, 20240003};
  const std::int64_t ages[] = {18, 19, 20};
  const std::int64_t sexes[] = {0, 1, 0};
  for (int i = 0; i < 3; ++i) {
    const std::string prefix = "students[" + std::to_string(i) + "]";
    Expect<std::int64_t>(reflector, buffer, prefix + ".person_type", 3);
    Expect<std::int64_t>(reflector, buffer, prefix + ".person_number",
                         numbers[i]);
    ExpectString(reflector, buffer, prefix + ".person_name", names[i]);
    Expect<std::int64_t>(reflector, buffer, prefix + ".sex", sexes[i]);
    Expect<std::int64_t>(reflector, buffer, prefix + ".age", ages[i]);
  }

  // unused student slots must stay all zero
  Expect<std::int64_t>(reflector, buffer, "students[3].person_type", 0);
  Expect<std::int64_t>(reflector, buffer, "students[3].person_number", 0);
  ExpectString(reflector, buffer, "students[3].person_name", "");
  Expect<std::int64_t>(reflector, buffer, "students[29].person_number", 0);

  if (g_failures != 0) {
    std::printf("FAILED: %d/%d checks failed\n", g_failures, g_checks);
    return 1;
  }
  std::printf("PASS: all %d checks passed (type=%s, payload=%zu bytes)\n",
              g_checks, typeName, bytes.size());
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) {
    std::fprintf(stderr,
                 "usage: check_struct_define <meta.bin> <payload.bin> [type]\n");
    return 1;
  }
  return Run(argv[1], argv[2], argc > 3 ? argv[3] : "class_info_t");
}
