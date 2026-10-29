#include "astmeta/string_table.hpp"

namespace astmeta {

std::uint32_t StringTable::Intern(std::string_view text) {
  const auto it = lookup_.find(std::string(text));
  if (it != lookup_.end()) return it->second;
  const std::uint32_t sid = Append(text);
  lookup_.emplace(strings_.back(), sid);
  return sid;
}

std::uint32_t StringTable::Append(std::string_view text) {
  const std::uint32_t sid = static_cast<std::uint32_t>(strings_.size());
  strings_.emplace_back(text);
  return sid;
}

const std::string& StringTable::At(std::uint32_t sid) const {
  static const std::string kEmpty;
  if (sid >= strings_.size()) return kEmpty;
  return strings_[sid];
}

void StringTable::clear() {
  strings_.clear();
  lookup_.clear();
}

}  // namespace astmeta
