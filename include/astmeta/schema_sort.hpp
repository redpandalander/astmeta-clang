#ifndef ASTMETA_SCHEMA_SORT_HPP
#define ASTMETA_SCHEMA_SORT_HPP

#include "astmeta/model.hpp"

namespace astmeta {

// Stable sort by name: types by name, fields within a type by name (anonymous padding last).
// Used by FormatOptions::stable_order to ease diffing; does not change semantics.
Schema SortedSchema(const Schema& schema);

}  // namespace astmeta

#endif /* ASTMETA_SCHEMA_SORT_HPP */
