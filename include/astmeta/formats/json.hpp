#ifndef ASTMETA_FORMATS_JSON_HPP
#define ASTMETA_FORMATS_JSON_HPP

#include <memory>

namespace astmeta {

class ISerializer;
class IDeserializer;

// JSON plain-text format
inline constexpr char kJsonExtension[] = ".json";
inline constexpr char kJsonFormatTag[] = "astmeta";

std::unique_ptr<ISerializer> MakeJsonWriter();
std::unique_ptr<IDeserializer> MakeJsonReader();

}  // namespace astmeta

#endif /* ASTMETA_FORMATS_JSON_HPP */
