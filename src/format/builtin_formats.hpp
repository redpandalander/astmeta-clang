#ifndef ASTMETA_FORMAT_BUILTIN_FORMATS_HPP
#define ASTMETA_FORMAT_BUILTIN_FORMATS_HPP

namespace astmeta {

class FormatRegistry;

// Register built-in backends (bin / json / c-header / csv). Called once by FormatRegistry::Instance().
void RegisterBuiltinFormats(FormatRegistry& registry);

}  // namespace astmeta

#endif /* ASTMETA_FORMAT_BUILTIN_FORMATS_HPP */
