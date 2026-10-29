#ifndef ASTMETA_ANALYZE_PACK_SCAN_HPP
#define ASTMETA_ANALYZE_PACK_SCAN_HPP

#include <filesystem>
#include <string>
#include <vector>

#include "astmeta/analyze/diagnostic.hpp"

namespace astmeta {

//  source text scan: reports only pack directives written directly in source
// #pragma pack(2/4/8)(including push forms); macro-generated ones are not guaranteed to be detected.
struct PackPragma {
  SourceLoc loc;
  std::string text;  // raw directive text
};

// Scan the given files and follow quoted local #include directives (no system headers, no macro expansion).
// Results are sorted by (file, line) for stable diagnostics.
std::vector<PackPragma> ScanPackPragmas(
    const std::vector<std::filesystem::path>& files,
    const std::vector<std::filesystem::path>& includeDirs);

}  // namespace astmeta

#endif /* ASTMETA_ANALYZE_PACK_SCAN_HPP */
