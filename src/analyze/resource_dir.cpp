#include "resource_dir.hpp"

#include <clang-c/Index.h>

#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace astmeta {
namespace {

bool DirectoryHasBuiltinHeaders(const std::filesystem::path& directory) {
  std::error_code error;
  return std::filesystem::is_directory(directory / "include", error);
}

}  // namespace

std::filesystem::path ExecutablePath() {
#ifdef _WIN32
  std::vector<wchar_t> buffer(4096);
  const DWORD length = GetModuleFileNameW(nullptr, buffer.data(),
                                          static_cast<DWORD>(buffer.size()));
  if (length == 0 || length >= buffer.size()) return {};
  return std::filesystem::path(std::wstring(buffer.data(), length));
#else
  std::vector<char> buffer(4096);
  const ssize_t length = readlink("/proc/self/exe", buffer.data(), buffer.size());
  if (length <= 0) return {};
  return std::filesystem::path(std::string(buffer.data(), static_cast<std::size_t>(length)));
#endif
}

std::string ClangVersionMajor() {
  const CXString version = clang_getClangVersion();
  const std::string text = clang_getCString(version);
  clang_disposeString(version);

  // "clang version 20.1.1" -> "20"
  const std::size_t digits = text.find_first_of("0123456789");
  if (digits == std::string::npos) return "20";
  std::size_t end = digits;
  while (end < text.size() && text[end] >= '0' && text[end] <= '9') ++end;
  return text.substr(digits, end - digits);
}

Result<std::filesystem::path> ResolveResourceDir(
    const std::string& userValue, const std::filesystem::path& executablePath) {
  std::error_code error;

  if (!userValue.empty()) {
    const std::filesystem::path directory(userValue);
    if (!std::filesystem::is_directory(directory, error)) {
      return MakeError(ErrorCode::Usage,
                       "specified --resource-dir does not exist: " + directory.string());
    }
    return directory;
  }

  const std::string major = ClangVersionMajor();
  std::vector<std::filesystem::path> candidates;
  if (!executablePath.empty()) {
    const std::filesystem::path directory = executablePath.parent_path();
    candidates.push_back(directory / "lib" / "clang" / major);
    candidates.push_back(directory / ".." / "third_party" / "libclang" / "lib" /
                         "clang" / major);
    candidates.push_back(directory / ".." / ".." / "third_party" / "libclang" /
                         "lib" / "clang" / major);
  }
#ifdef ASTMETA_SOURCE_DIR
  candidates.push_back(std::filesystem::path(ASTMETA_SOURCE_DIR) /
                       "third_party" / "libclang" / "lib" / "clang" / major);
#endif

  for (const std::filesystem::path& candidate : candidates) {
    if (DirectoryHasBuiltinHeaders(candidate)) return candidate;
  }

  return MakeError(
      ErrorCode::Io,
      "cannot find the clang builtin header resource directory (looked for lib/clang/" + major +
          "/include). Copy third_party/libclang/lib/clang/" + major +
          " next to the executable as lib/clang/" + major +
          ", or pass --resource-dir explicitly");
}

}  // namespace astmeta
