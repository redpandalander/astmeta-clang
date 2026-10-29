#include "detect.hpp"

#include <algorithm>
#include <cstring>
#include <string_view>

namespace astmeta {
namespace {

constexpr std::size_t kJsonSniffBytes = 64;
constexpr std::size_t kCHeaderSniffBytes = 256;

std::string_view View(const std::uint8_t* head, std::size_t size) {
  return std::string_view(reinterpret_cast<const char*>(head), size);
}

bool IsSpace(char c) {
  return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

}  // namespace

bool SniffBin(const std::uint8_t* head, std::size_t size) {
  if (head == nullptr || size < 4) return false;
  return head[0] == 'A' && head[1] == 'S' && head[2] == 'T' && head[3] == 'M';
}

bool SniffJson(const std::uint8_t* head, std::size_t size) {
  if (head == nullptr || size == 0) return false;
  const std::string_view view = View(head, std::min(size, kJsonSniffBytes));
  std::size_t index = 0;
  while (index < view.size() && IsSpace(view[index])) ++index;
  if (index >= view.size()) return false;
  if (view[index] != '{' && view[index] != '[') return false;
  return view.find("\"schema_version\"") != std::string_view::npos;
}

bool SniffCsv(const std::uint8_t* head, std::size_t size) {
  if (head == nullptr || size == 0) return false;
  const std::string_view view = View(head, size);
  const std::size_t eol = view.find('\n');
  const std::string_view firstLine = view.substr(0, eol);
  return firstLine.find("type,field,") != std::string_view::npos;
}

bool SniffCHeader(const std::uint8_t* head, std::size_t size) {
  if (head == nullptr || size == 0) return false;
  const std::string_view view = View(head, std::min(size, kCHeaderSniffBytes));
  return view.find("ASTMETA_GENERATED") != std::string_view::npos;
}

}  // namespace astmeta
