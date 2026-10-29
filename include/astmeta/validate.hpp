#ifndef ASTMETA_VALIDATE_HPP
#define ASTMETA_VALIDATE_HPP

#include "astmeta/model.hpp"

namespace astmeta {

// Uses only data inside the model; clang is not needed.
// Returns the first violation; returns ok when valid. load() does not call it.
Result<void> Validate(const Schema& schema);

}  // namespace astmeta

#endif /* ASTMETA_VALIDATE_HPP */
