#ifndef ASTMETA_SOURCE_LOC_HPP
#define ASTMETA_SOURCE_LOC_HPP

#include <cstdint>
#include <string>

namespace astmeta {

// Source location; used for diagnostics during analysis, written to the descriptor only for troubleshooting.
struct SourceLoc {
  std::string file;
  std::uint32_t line = 0;
  std::uint32_t column = 0;

  bool empty() const { return file.empty() && line == 0 && column == 0; }
};

}  // namespace astmeta

#endif /* ASTMETA_SOURCE_LOC_HPP */
