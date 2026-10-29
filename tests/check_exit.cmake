# Assert the exact CLI exit code.
#
# Usage (called from add_test):
#   cmake -DEXPECT=3 -DEXE=<astmeta> "-DARGS=analyse;<file>" -P check_exit.cmake
#
# -DARGS is separated by semicolons; CMake treats it as a list, with no shell
# expansion.

if(NOT DEFINED EXE)
  message(FATAL_ERROR "EXE is not set")
endif()
if(NOT DEFINED EXPECT)
  message(FATAL_ERROR "EXPECT is not set")
endif()

set(_command "${EXE}")
if(DEFINED ARGS)
  list(APPEND _command ${ARGS})
endif()

execute_process(
  COMMAND ${_command}
  RESULT_VARIABLE _code
  OUTPUT_QUIET
  ERROR_QUIET)

if(NOT _code EQUAL EXPECT)
  message(FATAL_ERROR "exit code ${_code}, expected ${EXPECT}; command: ${_command}")
endif()
