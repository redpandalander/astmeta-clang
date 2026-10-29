#ifndef ASTMETA_VERSION_HPP
#define ASTMETA_VERSION_HPP

// Tool and descriptor format version: a major mismatch is rejected, a minor bump may only append at the end of the file.
#define ASTMETA_VERSION_MAJOR 0
#define ASTMETA_VERSION_MINOR 1
#define ASTMETA_VERSION_PATCH 0
#define ASTMETA_VERSION_STRING "0.1.0"

namespace astmeta {

inline constexpr char kGeneratorName[] = "astmeta";
inline constexpr char kGeneratorVersion[] = ASTMETA_VERSION_STRING;

}  // namespace astmeta

#endif /* ASTMETA_VERSION_HPP */
