#ifndef ASTMETA_ANALYZE_CLANG_UTIL_HPP
#define ASTMETA_ANALYZE_CLANG_UTIL_HPP

#include <clang-c/Index.h>

#include <cstdint>
#include <string>
#include <utility>

#include "astmeta/result.hpp"
#include "astmeta/source_loc.hpp"

namespace astmeta {

inline std::string ClangString(CXString value) {
  const char* text = clang_getCString(value);
  std::string result = text != nullptr ? text : "";
  clang_disposeString(value);
  return result;
}

inline SourceLoc CursorLoc(CXCursor cursor) {
  SourceLoc loc;
  CXFile file = nullptr;
  unsigned line = 0;
  unsigned column = 0;
  unsigned offset = 0;
  clang_getExpansionLocation(clang_getCursorLocation(cursor), &file, &line,
                             &column, &offset);
  if (file != nullptr) loc.file = ClangString(clang_getFileName(file));
  loc.line = static_cast<std::uint32_t>(line);
  loc.column = static_cast<std::uint32_t>(column);
  return loc;
}

inline std::string CursorSpelling(CXCursor cursor) {
  return ClangString(clang_getCursorSpelling(cursor));
}

inline std::string TypeSpelling(CXType type) {
  return ClangString(clang_getTypeSpelling(type));
}

inline std::string CursorUsr(CXCursor cursor) {
  return ClangString(clang_getCursorUSR(cursor));
}

inline std::string CursorFilePath(CXCursor cursor) {
  return CursorLoc(cursor).file;
}

inline bool IsInSystemHeader(CXCursor cursor) {
  return clang_Location_isInSystemHeader(clang_getCursorLocation(cursor)) != 0;
}

// Build an error with an error code and source location (for diagnostics).
inline Error ErrorAt(CXCursor cursor, ErrorCode code, std::string message) {
  Error error(code, std::move(message));
  if (!clang_Cursor_isNull(cursor)) error.SetSourceLoc(CursorLoc(cursor));
  return error;
}

}  // namespace astmeta

#endif /* ASTMETA_ANALYZE_CLANG_UTIL_HPP */
