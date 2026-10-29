#ifndef ASTMETA_ANALYZE_SCOPE_FILTER_HPP
#define ASTMETA_ANALYZE_SCOPE_FILTER_HPP

#include <string>
#include <string_view>

namespace astmeta {

// Scope filter: by default analyze the input files and their non-system includes.
struct ScopeFilterOptions {
  bool includeSystemHeaders = false;  // --all
  std::string includeFilter;          // --include-filter=GLOB
};

class ScopeFilter {
 public:
  explicit ScopeFilter(ScopeFilterOptions options);

  bool Accept(const std::string& filePath, bool isSystemHeader) const;
  bool hasIncludeFilter() const { return !options_.includeFilter.empty(); }

 private:
  ScopeFilterOptions options_;
};

// Simple GLOB: '*' matches any string, '?' matches one character; path separators are normalized to '/',
// matching is case-insensitive on Windows.
bool GlobMatch(std::string_view pattern, std::string_view text);

std::string NormalizePathForGlob(std::string_view path);

}  // namespace astmeta

#endif /* ASTMETA_ANALYZE_SCOPE_FILTER_HPP */
