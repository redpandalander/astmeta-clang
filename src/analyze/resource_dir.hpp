#ifndef ASTMETA_ANALYZE_RESOURCE_DIR_HPP
#define ASTMETA_ANALYZE_RESOURCE_DIR_HPP

#include <filesystem>
#include <string>

#include "astmeta/result.hpp"

namespace astmeta {

// Path of the current executable (Windows: GetModuleFileNameW; Linux: /proc/self/exe).
std::filesystem::path ExecutablePath();

// libclang major version, e.g. "20" (used to locate lib/clang/<ver>/include).
std::string ClangVersionMajor();

// Resolve the clang builtin header resource directory: an explicit --resource-dir wins;
// otherwise derive it from the executable directory (with a source-tree fallback).
Result<std::filesystem::path> ResolveResourceDir(
    const std::string& userValue, const std::filesystem::path& executablePath);

}  // namespace astmeta

#endif /* ASTMETA_ANALYZE_RESOURCE_DIR_HPP */
