// Read the same test payload through the access macros of the c-header generated
// by astmeta, cross-checking the C++ reflection result.
// Generate the header before compiling:
//   astmeta analyse tests/cases/struct_define.h -I tests/shim --format=c-header
//           -o build/struct_define_meta.h
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "struct_define_meta.h"

#define TEACHER_OFFSET 4
#define STUDENT_COUNT_OFFSET 267
#define STUDENTS_OFFSET 268
#define PERSON_INFO_SIZE 263

static int g_failures;

static void check(int ok, const char* what) {
  if (!ok) {
    printf("FAIL: %s\n", what);
    ++g_failures;
  }
}

static void read_name(const uint8_t* person, char* out, size_t capacity) {
  size_t i = 0;
  for (; i + 1 < capacity && i < 255; ++i) {
    const char ch = (char)PERSON_INFO_T_PERSON_NAME(person, i);
    out[i] = ch;
    if (ch == '\0') break;
  }
  out[i] = '\0';
}

static void check_person(const uint8_t* person, int type, uint32_t number,
                         const char* name, int sex, int age) {
  char buffer[256];
  check(PERSON_INFO_T_PERSON_TYPE(person) == type, "person_type");
  check(PERSON_INFO_T_PERSON_NUMBER(person) == number, "person_number");
  read_name(person, buffer, sizeof(buffer));
  check(strcmp(buffer, name) == 0, "person_name");
  check(PERSON_INFO_T_SEX(person) == sex, "sex");
  check(PERSON_INFO_T_AGE(person) == age, "age");
}

int main(int argc, char** argv) {
  if (argc < 2) {
    fprintf(stderr, "usage: check_struct_define_c <payload.bin>\n");
    return 1;
  }
  uint8_t buffer[CLASS_INFO_T_SIZE];
  FILE* file = fopen(argv[1], "rb");
  if (file == NULL) {
    fprintf(stderr, "cannot open %s\n", argv[1]);
    return 2;
  }
  const size_t read = fread(buffer, 1, sizeof(buffer), file);
  fclose(file);
  if (read != sizeof(buffer)) {
    fprintf(stderr, "size mismatch: %zu != %d\n", read, CLASS_INFO_T_SIZE);
    return 2;
  }

  check(CLASS_INFO_T_CLASS_NUMBER(buffer) == 20240001u, "class_number");
  check(buffer[STUDENT_COUNT_OFFSET] == 3, "student_count");

  check_person(buffer + TEACHER_OFFSET, 2, 1001, "teacher_zhang", 1, 45);

  const uint32_t numbers[3] = {20240001u, 20240002u, 20240003u};
  const char* names[3] = {"alice", "bob", "carol"};
  const int sexes[3] = {0, 1, 0};
  const int ages[3] = {18, 19, 20};
  for (int i = 0; i < 3; ++i) {
    check_person(buffer + STUDENTS_OFFSET + i * PERSON_INFO_SIZE, 3, numbers[i],
                 names[i], sexes[i], ages[i]);
  }

  const uint8_t* unused = buffer + STUDENTS_OFFSET + 3 * PERSON_INFO_SIZE;
  check(PERSON_INFO_T_PERSON_TYPE(unused) == 0, "students[3].person_type");
  check(PERSON_INFO_T_PERSON_NUMBER(unused) == 0, "students[3].person_number");

  if (g_failures != 0) {
    printf("FAILED: %d checks failed\n", g_failures);
    return 1;
  }
  printf("PASS: c-header macro reads match the test data (%d bytes)\n",
         CLASS_INFO_T_SIZE);
  return 0;
}
