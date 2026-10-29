cmake_minimum_required(VERSION 3.20)

project(ast_struct_analyse VERSION 0.1.0 LANGUAGES CXX)

# Keep single-config generators usable when no build type is given: a Debug
# default makes the performance-budget check in astmeta_bench opt-in.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
  add_compile_options(/source-charset:utf-8 /execution-charset:utf-8 /W4)
else()
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

# Payload byte order: a compile-time option, little-endian by default.
option(ASTMETA_PAYLOAD_BYTE_ORDER "Payload byte order: 0=little 1=big" 0)
option(ASTMETA_BUILD_ANALYZE "Build the libclang-based analyzer" ON)
option(ASTMETA_BUILD_TESTS "Build tests" ON)
option(ASTMETA_BUILD_EXAMPLES "Build examples" ON)

# ---------------------------------------------------------------- core

add_library(astmeta_core STATIC
  src/core/result.cpp
  src/model/schema.cpp
  src/model/validate.cpp
  src/model/equals.cpp
  src/model/sort.cpp
  src/format/byte_sink.cpp
  src/format/byte_source.cpp
  src/format/string_table.cpp
  src/format/registry.cpp
  src/format/detect.cpp
  src/format/builtin_formats.cpp
  src/format/io.cpp
  src/format/crc32.cpp
  src/format/bin_writer.cpp
  src/format/bin_reader.cpp
  src/format/json_writer.cpp
  src/format/json_reader.cpp
  src/format/c_header_writer.cpp
  src/format/csv_writer.cpp
  src/reflect/bits.cpp
  src/reflect/reflector.cpp
  src/reflect/payload_json.cpp
)
target_include_directories(astmeta_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_include_directories(astmeta_core PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/format")
target_compile_definitions(astmeta_core PUBLIC
  ASTMETA_PAYLOAD_BYTE_ORDER=${ASTMETA_PAYLOAD_BYTE_ORDER})
add_library(astmeta::core ALIAS astmeta_core)

# ---------------------------------------------------------------- analyze

if(ASTMETA_BUILD_ANALYZE)
  set(ASTMETA_CLANG_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/third_party/libclang" CACHE PATH
      "Root of the bundled libclang distribution")
  set(ASTMETA_CLANG_BIN "${ASTMETA_CLANG_ROOT}/bin")
  set(ASTMETA_CLANG_LIB "${ASTMETA_CLANG_ROOT}/lib")
  set(ASTMETA_CLANG_INCLUDE "${ASTMETA_CLANG_ROOT}/include")
  set(ASTMETA_CLANG_VERSION "20" CACHE STRING "clang major version for lib/clang/<ver>")
  set(ASTMETA_CLANG_RESOURCE_DIR "${ASTMETA_CLANG_ROOT}/lib/clang/${ASTMETA_CLANG_VERSION}")

  add_library(astmeta_libclang SHARED IMPORTED)
  if(MSVC)
    set_target_properties(astmeta_libclang PROPERTIES
      IMPORTED_LOCATION "${ASTMETA_CLANG_BIN}/libclang.dll"
      IMPORTED_IMPLIB "${ASTMETA_CLANG_LIB}/libclang.lib"
      INTERFACE_INCLUDE_DIRECTORIES "${ASTMETA_CLANG_INCLUDE}")
  elseif(WIN32)
    # MinGW: ld links the DLL directly; the libclang.lib import library is in
    # MSVC format and is not used.
    set_target_properties(astmeta_libclang PROPERTIES
      IMPORTED_LOCATION "${ASTMETA_CLANG_BIN}/libclang.dll"
      IMPORTED_IMPLIB "${ASTMETA_CLANG_BIN}/libclang.dll"
      INTERFACE_INCLUDE_DIRECTORIES "${ASTMETA_CLANG_INCLUDE}")
  else()
    find_package(LLVM REQUIRED CONFIG)
    find_library(ASTMETA_LIBCLANG NAMES clang libclang HINTS ${LLVM_LIBRARY_DIRS})
    add_library(astmeta_libclang UNKNOWN IMPORTED)
    set_target_properties(astmeta_libclang PROPERTIES
      IMPORTED_LOCATION "${ASTMETA_LIBCLANG}"
      INTERFACE_INCLUDE_DIRECTORIES "${LLVM_INCLUDE_DIRS}")
  endif()

  add_library(astmeta_analyze STATIC
    src/analyze/diagnostics.cpp
    src/analyze/pack_scan.cpp
    src/analyze/scope_filter.cpp
    src/analyze/resource_dir.cpp
    src/analyze/type_mapper.cpp
    src/analyze/bitfield_collector.cpp
    src/analyze/clang_analyzer.cpp
  )
  target_include_directories(astmeta_analyze
    PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include"
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/analyze")
  target_compile_definitions(astmeta_analyze PRIVATE
    ASTMETA_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(astmeta_analyze PUBLIC astmeta_core PRIVATE astmeta_libclang)
  add_library(astmeta::analyze ALIAS astmeta_analyze)

  add_executable(astmeta tools/astmeta_main.cpp)
  target_link_libraries(astmeta PRIVATE astmeta_analyze)

  # The libclang runtime and builtin header resources are deployed only once.
  # All executable targets share one output directory, so astmeta's directory
  # is used here to avoid concurrent POST_BUILD copies per target.
  add_custom_target(astmeta_runtime ALL
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${ASTMETA_CLANG_BIN}/libclang.dll" "$<TARGET_FILE_DIR:astmeta>"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${ASTMETA_CLANG_RESOURCE_DIR}"
            "$<TARGET_FILE_DIR:astmeta>/lib/clang/${ASTMETA_CLANG_VERSION}"
    DEPENDS astmeta
    COMMENT "Deploying libclang runtime next to the binaries")
endif()

# ---------------------------------------------------------------- examples

if(ASTMETA_BUILD_EXAMPLES AND ASTMETA_BUILD_ANALYZE)
  foreach(example
      01_in_memory 02_roundtrip 03_custom_format 05_emit_c_header)
    add_executable(${example} "examples/${example}.cpp")
    target_link_libraries(${example} PRIVATE astmeta_analyze)
  endforeach()

  add_executable(04_reflect_buffer examples/04_reflect_buffer.cpp)
  target_link_libraries(04_reflect_buffer PRIVATE astmeta_core)
endif()

# ---------------------------------------------------------------- tests

if(ASTMETA_BUILD_TESTS)
  enable_testing()
  add_executable(astmeta_tests tests/main.cpp)
  target_include_directories(astmeta_tests PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src/format"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/analyze")
  target_compile_definitions(astmeta_tests PRIVATE
    ASTMETA_TEST_CASES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/cases")
  if(ASTMETA_BUILD_ANALYZE)
    target_link_libraries(astmeta_tests PRIVATE astmeta_analyze)
    add_dependencies(astmeta_tests astmeta astmeta_runtime)

    add_test(NAME cli_analyse_sample
      COMMAND astmeta analyse "${CMAKE_CURRENT_SOURCE_DIR}/tests/cases/sample.h"
              -o "${CMAKE_CURRENT_BINARY_DIR}/cli_sample.bin")
    add_test(NAME cli_analyse_json
      COMMAND astmeta analyse "${CMAKE_CURRENT_SOURCE_DIR}/tests/cases/sample.h"
              --format=json -o "${CMAKE_CURRENT_BINARY_DIR}/cli_sample.json")
    add_test(NAME cli_verify_bin
      COMMAND astmeta verify "${CMAKE_CURRENT_BINARY_DIR}/cli_sample.bin")
    set_tests_properties(cli_verify_bin PROPERTIES DEPENDS cli_analyse_sample)
    add_test(NAME cli_probe_bin
      COMMAND astmeta verify "${CMAKE_CURRENT_BINARY_DIR}/cli_sample.bin" --probe)
    set_tests_properties(cli_probe_bin PROPERTIES DEPENDS cli_analyse_sample
      PASS_REGULAR_EXPRESSION "bin")
    add_test(NAME cli_dump_verify
      COMMAND astmeta dump "${CMAKE_CURRENT_BINARY_DIR}/cli_sample.bin" --verify --compact)
    set_tests_properties(cli_dump_verify PROPERTIES DEPENDS cli_analyse_sample
      PASS_REGULAR_EXPRESSION "schema_version")
    add_test(NAME cli_info COMMAND astmeta info)

    # Exit code matrix: assert 0/1/2/3/4/5 exactly.
    set(ASTMETA_EXIT_CHECK "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_exit.cmake")
    add_test(NAME exit_0_verify
      COMMAND ${CMAKE_COMMAND} -DEXPECT=0 -DEXE=$<TARGET_FILE:astmeta>
              "-DARGS=verify;${CMAKE_CURRENT_BINARY_DIR}/cli_sample.bin"
              -P "${ASTMETA_EXIT_CHECK}")
    set_tests_properties(exit_0_verify PROPERTIES DEPENDS cli_analyse_sample)
    add_test(NAME exit_1_usage
      COMMAND ${CMAKE_COMMAND} -DEXPECT=1 -DEXE=$<TARGET_FILE:astmeta>
              "-DARGS=analyse;--bogus" -P "${ASTMETA_EXIT_CHECK}")
    add_test(NAME exit_2_io
      COMMAND ${CMAKE_COMMAND} -DEXPECT=2 -DEXE=$<TARGET_FILE:astmeta>
              "-DARGS=verify;${CMAKE_CURRENT_BINARY_DIR}/missing_meta.bin"
              -P "${ASTMETA_EXIT_CHECK}")
    add_test(NAME exit_3_invalid_schema
      COMMAND ${CMAKE_COMMAND} -DEXPECT=3 -DEXE=$<TARGET_FILE:astmeta>
              "-DARGS=analyse;${CMAKE_CURRENT_SOURCE_DIR}/tests/cases/bf_half.h"
              -P "${ASTMETA_EXIT_CHECK}")
    add_test(NAME exit_4_format
      COMMAND ${CMAKE_COMMAND} -DEXPECT=4 -DEXE=$<TARGET_FILE:astmeta>
              "-DARGS=dump;${CMAKE_CURRENT_SOURCE_DIR}/CMakeLists.txt"
              -P "${ASTMETA_EXIT_CHECK}")
    add_test(NAME exit_5_corrupt
      COMMAND ${CMAKE_COMMAND} -DEXPECT=5 -DEXE=$<TARGET_FILE:astmeta>
              "-DARGS=verify;${CMAKE_CURRENT_SOURCE_DIR}/tests/cases/corrupt.bin"
              -P "${ASTMETA_EXIT_CHECK}")
    add_test(NAME exit_0_warning_ok
      COMMAND ${CMAKE_COMMAND} -DEXPECT=0 -DEXE=$<TARGET_FILE:astmeta>
              "-DARGS=analyse;${CMAKE_CURRENT_SOURCE_DIR}/tests/cases/empty.h;-o;${CMAKE_CURRENT_BINARY_DIR}/empty_meta.bin"
              -P "${ASTMETA_EXIT_CHECK}")
    add_test(NAME exit_3_werror
      COMMAND ${CMAKE_COMMAND} -DEXPECT=3 -DEXE=$<TARGET_FILE:astmeta>
              "-DARGS=analyse;${CMAKE_CURRENT_SOURCE_DIR}/tests/cases/empty.h;--Werror"
              -P "${ASTMETA_EXIT_CHECK}")

    if(ASTMETA_BUILD_EXAMPLES)
      add_test(NAME example_01_in_memory
        COMMAND 01_in_memory "${CMAKE_CURRENT_SOURCE_DIR}/tests/cases/sample.h")
      add_test(NAME example_02_roundtrip
        COMMAND 02_roundtrip "${CMAKE_CURRENT_SOURCE_DIR}/tests/cases/sample.h")
      set_tests_properties(example_02_roundtrip PROPERTIES
        PASS_REGULAR_EXPRESSION "equal=true")
      add_test(NAME example_03_custom_format
        COMMAND 03_custom_format "${CMAKE_CURRENT_SOURCE_DIR}/tests/cases/sample.h")
      set_tests_properties(example_03_custom_format PROPERTIES
        PASS_REGULAR_EXPRESSION "\\[\\[types\\]\\]")
      add_test(NAME example_05_emit_c_header
        COMMAND 05_emit_c_header "${CMAKE_CURRENT_SOURCE_DIR}/tests/cases/sample.h"
                "${CMAKE_CURRENT_BINARY_DIR}/example05_meta.h")
      set_tests_properties(example_05_emit_c_header PROPERTIES
        PASS_REGULAR_EXPRESSION "wrote")
    endif()
    add_test(NAME cli_invalid_schema_rejected
      COMMAND astmeta analyse "${CMAKE_CURRENT_SOURCE_DIR}/tests/cases/bf_half.h")
    set_tests_properties(cli_invalid_schema_rejected PROPERTIES WILL_FAIL TRUE)
    add_test(NAME cli_bad_target_rejected
      COMMAND astmeta analyse "${CMAKE_CURRENT_SOURCE_DIR}/tests/cases/sample.h"
              --target=arm64-apple-darwin)
    set_tests_properties(cli_bad_target_rejected PROPERTIES WILL_FAIL TRUE)
  else()
    target_link_libraries(astmeta_tests PRIVATE astmeta_core)
  endif()
  add_test(NAME unit COMMAND astmeta_tests)

  if(ASTMETA_BUILD_ANALYZE)
    add_executable(astmeta_bench tests/bench/bench_main.cpp)
    target_link_libraries(astmeta_bench PRIVATE astmeta_analyze)
    target_compile_definitions(astmeta_bench PRIVATE
      "ASTMETA_BENCH_ENFORCE=$<IF:$<CONFIG:Debug>,0,1>")
    add_test(NAME bench_10k COMMAND astmeta_bench)
    set_tests_properties(bench_10k PROPERTIES TIMEOUT 180 LABELS performance)

    # struct_define.h end to end: analyze the header, then validate the
    # committed test payload through reflection.
    add_executable(struct_define_gen tests/tools/gen_struct_define_data.cpp)
    target_include_directories(struct_define_gen PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/tests")
    add_executable(struct_define_check tests/tools/check_struct_define.cpp)
    target_link_libraries(struct_define_check PRIVATE astmeta_core)

    add_test(NAME e2e_struct_define_meta
      COMMAND astmeta analyse "${CMAKE_CURRENT_SOURCE_DIR}/tests/cases/struct_define.h"
              -I "${CMAKE_CURRENT_SOURCE_DIR}/tests/shim"
              -o "${CMAKE_CURRENT_BINARY_DIR}/struct_define_meta.bin")
    add_test(NAME e2e_struct_define_read
      COMMAND struct_define_check
              "${CMAKE_CURRENT_BINARY_DIR}/struct_define_meta.bin"
              "${CMAKE_CURRENT_SOURCE_DIR}/tests/data/struct_define_data.bin")
    set_tests_properties(e2e_struct_define_read PROPERTIES
      DEPENDS e2e_struct_define_meta
      PASS_REGULAR_EXPRESSION "PASS")

    add_test(NAME cli_decode_struct_define
      COMMAND astmeta decode "${CMAKE_CURRENT_BINARY_DIR}/struct_define_meta.bin"
              "${CMAKE_CURRENT_SOURCE_DIR}/tests/data/struct_define_data.bin"
              --type class_info_t --compact)
    set_tests_properties(cli_decode_struct_define PROPERTIES
      DEPENDS e2e_struct_define_meta
      PASS_REGULAR_EXPRESSION "\"class_number\":20240001")
    add_test(NAME cli_decode_strings
      COMMAND astmeta decode "${CMAKE_CURRENT_BINARY_DIR}/struct_define_meta.bin"
              "${CMAKE_CURRENT_SOURCE_DIR}/tests/data/struct_define_data.bin"
              --type class_info_t --strings --compact)
    set_tests_properties(cli_decode_strings PROPERTIES
      DEPENDS e2e_struct_define_meta
      PASS_REGULAR_EXPRESSION "\"person_name\":\"teacher_zhang\"")
    add_test(NAME cli_decode_string_field
      COMMAND astmeta decode "${CMAKE_CURRENT_BINARY_DIR}/struct_define_meta.bin"
              "${CMAKE_CURRENT_SOURCE_DIR}/tests/data/struct_define_data.bin"
              --type class_info_t --string person_name --compact)
    set_tests_properties(cli_decode_string_field PROPERTIES
      DEPENDS e2e_struct_define_meta
      PASS_REGULAR_EXPRESSION "\"person_name\":\"teacher_zhang\"")
    add_test(NAME cli_decode_list_types
      COMMAND astmeta decode "${CMAKE_CURRENT_BINARY_DIR}/struct_define_meta.bin"
              --list-types)
    set_tests_properties(cli_decode_list_types PROPERTIES
      DEPENDS e2e_struct_define_meta
      PASS_REGULAR_EXPRESSION "class_info_t")
  endif()
endif()
