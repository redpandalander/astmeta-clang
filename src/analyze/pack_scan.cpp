#include "pack_scan.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace astmeta {
namespace {

struct PackDirective {
  bool matched = false;
  int value = 0;
  bool push = false;
  std::uint32_t column = 1;
};

void SkipSpace(const std::string& line, std::size_t* position) {
  while (*position < line.size() &&
         (line[*position] == ' ' || line[*position] == '\t')) {
    ++*position;
  }
}

bool MatchWord(const std::string& line, std::size_t* position, const char* word) {
  const std::size_t length = std::strlen(word);
  if (line.compare(*position, length, word) != 0) return false;
  *position += length;
  return true;
}

// Recognize #pragma pack(N) / #pragma pack(push, N) / #pragma pack(push,N).
PackDirective ParsePack(const std::string& line) {
  PackDirective result;
  std::size_t position = 0;
  SkipSpace(line, &position);
  if (position >= line.size() || line[position] != '#') return result;
  result.column = static_cast<std::uint32_t>(position) + 1;
  ++position;
  SkipSpace(line, &position);
  if (!MatchWord(line, &position, "pragma")) return result;
  SkipSpace(line, &position);
  if (!MatchWord(line, &position, "pack")) return result;
  SkipSpace(line, &position);
  if (position >= line.size() || line[position] != '(') return result;
  ++position;
  SkipSpace(line, &position);
  if (MatchWord(line, &position, "push")) {
    result.push = true;
    SkipSpace(line, &position);
    if (position < line.size() && line[position] == ',') {
      ++position;
      SkipSpace(line, &position);
    }
  }
  int value = 0;
  bool hasDigits = false;
  while (position < line.size() && line[position] >= '0' && line[position] <= '9') {
    value = value * 10 + (line[position] - '0');
    hasDigits = true;
    ++position;
  }
  if (!hasDigits) return result;
  result.matched = true;
  result.value = value;
  return result;
}

// Recognize #include "name" (quoted form only).
bool ParseLocalInclude(const std::string& line, std::string* name) {
  std::size_t position = 0;
  SkipSpace(line, &position);
  if (position >= line.size() || line[position] != '#') return false;
  ++position;
  SkipSpace(line, &position);
  if (!MatchWord(line, &position, "include")) return false;
  SkipSpace(line, &position);
  if (position >= line.size() || line[position] != '"') return false;
  ++position;
  const std::size_t start = position;
  while (position < line.size() && line[position] != '"') ++position;
  if (position >= line.size()) return false;
  name->assign(line, start, position - start);
  return !name->empty();
}

std::filesystem::path ResolveInclude(
    const std::filesystem::path& from, const std::string& name,
    const std::vector<std::filesystem::path>& includeDirs) {
  std::error_code error;
  const std::filesystem::path local = from.parent_path() / name;
  if (std::filesystem::exists(local, error)) return local;
  for (const std::filesystem::path& directory : includeDirs) {
    const std::filesystem::path candidate = directory / name;
    if (std::filesystem::exists(candidate, error)) return candidate;
  }
  return {};
}

bool IsViolatingPack(const PackDirective& directive) {
  return directive.matched &&
         (directive.value == 2 || directive.value == 4 || directive.value == 8);
}

}  // namespace

std::vector<PackPragma> ScanPackPragmas(
    const std::vector<std::filesystem::path>& files,
    const std::vector<std::filesystem::path>& includeDirs) {
  std::vector<PackPragma> violations;
  std::unordered_set<std::string> visited;
  std::vector<std::pair<std::filesystem::path, int>> pending;
  for (const std::filesystem::path& file : files) pending.emplace_back(file, 0);

  while (!pending.empty()) {
    const std::filesystem::path path = pending.back().first;
    const int depth = pending.back().second;
    pending.pop_back();

    std::error_code error;
    const std::filesystem::path canonical =
        std::filesystem::weakly_canonical(path, error);
    const std::string key = (error ? path : canonical).string();
    if (!visited.insert(key).second) continue;

    std::ifstream input(path, std::ios::binary);
    if (!input.is_open()) continue;  // missing input is reported by clang; skip here

    std::string line;
    std::uint32_t lineNumber = 0;
    while (std::getline(input, line)) {
      ++lineNumber;
      if (!line.empty() && line.back() == '\r') line.pop_back();

      const PackDirective directive = ParsePack(line);
      if (IsViolatingPack(directive)) {
        PackPragma violation;
        violation.loc.file = path.string();
        violation.loc.line = lineNumber;
        violation.loc.column = directive.column;
        violation.text = line;
        violations.push_back(std::move(violation));
      }

      if (depth < 32) {
        std::string name;
        if (ParseLocalInclude(line, &name)) {
          const std::filesystem::path resolved =
              ResolveInclude(path, name, includeDirs);
          if (!resolved.empty()) pending.emplace_back(resolved, depth + 1);
        }
      }
    }
  }

  std::sort(violations.begin(), violations.end(),
            [](const PackPragma& left, const PackPragma& right) {
              if (left.loc.file != right.loc.file) {
                return left.loc.file < right.loc.file;
              }
              return left.loc.line < right.loc.line;
            });
  return violations;
}

}  // namespace astmeta
