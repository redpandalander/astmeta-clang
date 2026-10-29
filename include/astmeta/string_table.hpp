#ifndef ASTMETA_STRING_TABLE_HPP
#define ASTMETA_STRING_TABLE_HPP

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace astmeta {

// String pool: the writer deduplicates via Intern, the reader builds the table in order via Append.
class StringTable {
 public:
  // Returns an existing id or appends; the empty string is valid.
  std::uint32_t Intern(std::string_view text);
  // Reader-side: appends in order of appearance without deduplication.
  std::uint32_t Append(std::string_view text);

  const std::string& At(std::uint32_t sid) const;
  std::size_t size() const { return strings_.size(); }
  void clear();

 private:
  std::vector<std::string> strings_;
  std::unordered_map<std::string, std::uint32_t> lookup_;
};

}  // namespace astmeta

#endif /* ASTMETA_STRING_TABLE_HPP */
