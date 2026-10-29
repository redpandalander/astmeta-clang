#ifndef ASTMETA_FORMATS_CSV_HPP
#define ASTMETA_FORMATS_CSV_HPP

#include <memory>

namespace astmeta {

class ISerializer;

inline constexpr char kCsvExtension[] = ".csv";

std::unique_ptr<ISerializer> MakeCsvWriter();

}  // namespace astmeta

#endif /* ASTMETA_FORMATS_CSV_HPP */
