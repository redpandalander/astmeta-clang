// Generate the test payload for struct_define.h.
// Compile with a C compiler so the struct layout matches the header; the output
// can be read directly by astmeta reflection.
#include <cstdio>
#include <cstring>

#include "cases/struct_define.h"

namespace {

constexpr const char* kDefaultOutput = "tests/data/struct_define_data.bin";

void FillPerson(person_info_t* person, uint16_t type, uint32_t number,
                const char* name, uint8_t sex, uint8_t age) {
  person->person_type = type;
  person->person_number = number;
  std::strncpy(person->person_name, name, sizeof(person->person_name) - 1);
  person->person_name[sizeof(person->person_name) - 1] = '\0';
  person->sex = sex;
  person->age = age;
}

}  // namespace

int main(int argc, char** argv) {
  static_assert(sizeof(person_info_t) == 263, "person_info_t layout changed");
  static_assert(sizeof(class_info_t) == 8158, "class_info_t layout changed");

  const char* outputPath = argc > 1 ? argv[1] : kDefaultOutput;

  class_info_t info;
  std::memset(&info, 0, sizeof(info));
  info.class_number = 20240001u;  // class number
  FillPerson(&info.class_teacher, PERSON_TYPE_TEACHER, 1001, "teacher_zhang", 1,
             45);
  info.student_count = 3;
  FillPerson(&info.students[0], PERSON_TYPE_STUDENT, 20240001, "alice", 0, 18);
  FillPerson(&info.students[1], PERSON_TYPE_STUDENT, 20240002, "bob", 1, 19);
  FillPerson(&info.students[2], PERSON_TYPE_STUDENT, 20240003, "carol", 0, 20);
  // students[3..29] stay all zero: person_type=0 (UNKNOWN) and an empty name.

  std::FILE* file = std::fopen(outputPath, "wb");
  if (file == nullptr) {
    std::fprintf(stderr, "cannot write %s\n", outputPath);
    return 2;
  }
  const std::size_t written = std::fwrite(&info, 1, sizeof(info), file);
  std::fclose(file);
  if (written != sizeof(info)) {
    std::fprintf(stderr, "incomplete write: %zu/%zu\n", written,
                 sizeof(info));
    return 2;
  }

  std::printf("wrote %s (%zu bytes)\n", outputPath, sizeof(info));
  return 0;
}
