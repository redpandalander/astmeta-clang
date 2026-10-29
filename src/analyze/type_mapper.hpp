#ifndef ASTMETA_ANALYZE_TYPE_MAPPER_HPP
#define ASTMETA_ANALYZE_TYPE_MAPPER_HPP

#include <clang-c/Index.h>

#include "astmeta/model.hpp"
#include "astmeta/result.hpp"

namespace astmeta {

// Record/typedef materialization is implemented by the analyzer.
// Returns the allocated TypeId; the same USR must always map to the same id.
class Materializer {
 public:
  virtual ~Materializer() = default;
  virtual Result<TypeId> MaterializeRecord(CXCursor decl) = 0;
  virtual Result<TypeId> MaterializeTypedef(CXCursor decl) = 0;
  virtual Result<TypeId> MaterializeEnum(CXCursor decl) = 0;
};

// Type mapping: follow the width and signedness of CXType;
// do not infer from spelling or platform macros.
class TypeMapper {
 public:
  explicit TypeMapper(Materializer& materializer) : materializer_(materializer) {}

  // Map non-array types; arrays are handled by the field layer.
  Result<TypeId> Map(CXType type, CXCursor decl) const;

  // Expand constant arrays and map the element type; flexible/VLA arrays are not supported here.
  Result<TypeId> MapElement(CXType type, CXCursor decl) const;

 private:
  Result<TypeId> MapLong(CXType type, CXCursor decl, bool isUnsigned) const;
  Result<TypeId> MapLongLong(CXType type, CXCursor decl, bool isUnsigned) const;

  Materializer& materializer_;
};

}  // namespace astmeta

#endif /* ASTMETA_ANALYZE_TYPE_MAPPER_HPP */
