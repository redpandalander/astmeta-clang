#include "scope_filter.hpp"

#include <cctype>
#include <string>
#include <string_view>
#include <utility>

namespace astmeta {
namespace {

char Lower(char c) {
  if (c >= 'A' && c <= 'Z') return static_cast<char>(c - 'A' + 'a');
  return c;
}

bool GlobMatchImpl(std::string_view pattern, std::size_t patternIndex,
                   std::string_view text, std::size_t textIndex) {
  while (patternIndex < pattern.size()) {
    const char token = pattern[patternIndex];
    if (token == '*') {
      // Collapse consecutive '*' characters.
      while (patternIndex < pattern.size() && pattern[patternIndex] == '*') {
        ++patternIndex;
      }
      if (patternIndex == pattern.size()) return true;
      for (std::size_t probe = textIndex; probe <= text.size(); ++probe) {
        if (GlobMatchImpl(pattern, patternIndex, text, probe)) return true;
      }
      return false;
    }
    if (textIndex >= text.size()) return false;
    if (token == '?') {
      ++patternIndex;
      ++textIndex;
      continue;
    }
    if (Lower(token) != Lower(text[textIndex])) return false;
    ++patternIndex;
    ++textIndex;
  }
  return textIndex == text.size();
}

}  // namespace

std::string NormalizePathForGlob(std::string_view path) {
  std::string normalized(path);
  for (char& c : normalized) {
    if (c == '\\') c = '/';
  }
  return normalized;
}

bool GlobMatch(std::string_view pattern, std::string_view text) {
  return GlobMatchImpl(NormalizePathForGlob(pattern), 0,
                       NormalizePathForGlob(text), 0);
}

ScopeFilter::ScopeFilter(ScopeFilterOptions options) : options_(std::move(options)) {}

bool ScopeFilter::Accept(const std::string& filePath, bool isSystemHeader) const {
  if (filePath.empty()) return false;
  if (isSystemHeader && !options_.includeSystemHeaders) return false;
  if (!options_.includeFilter.empty() &&
      !GlobMatch(options_.includeFilter, filePath)) {
    return false;
  }
  return true;
}

}  // namespace astmeta
