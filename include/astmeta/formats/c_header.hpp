#ifndef ASTMETA_FORMATS_C_HEADER_HPP
#define ASTMETA_FORMATS_C_HEADER_HPP

#include <memory>

namespace astmeta {

class ISerializer;

inline constexpr char kCHeaderExtension[] = ".h";

std::unique_ptr<ISerializer> MakeCHeaderWriter();

}  // namespace astmeta

#endif /* ASTMETA_FORMATS_C_HEADER_HPP */
