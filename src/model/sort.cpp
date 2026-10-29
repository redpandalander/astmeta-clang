#include "astmeta/schema_sort.hpp"

#include <algorithm>
#include <cstddef>
#include <numeric>
#include <vector>

namespace astmeta {

Schema SortedSchema(const Schema& schema) {
  Schema sorted;
  sorted.schema_version_major = schema.schema_version_major;
  sorted.schema_version_minor = schema.schema_version_minor;
  sorted.target = schema.target;
  sorted.generator = schema.generator;

  const std::size_t count = schema.types.size();
  std::vector<std::size_t> order(count);
  std::iota(order.begin(), order.end(), 0);
  std::stable_sort(order.begin(), order.end(),
                   [&schema](std::size_t left, std::size_t right) {
                     return schema.types[left].name < schema.types[right].name;
                   });

  // old index -> new TypeId
  std::vector<TypeId> idMap(count, kInvalidType);
  for (std::size_t newIndex = 0; newIndex < count; ++newIndex) {
    idMap[order[newIndex]] = static_cast<TypeId>(kFirstUserType + newIndex);
  }
  const auto remap = [&idMap](TypeId id) -> TypeId {
    if (!IsUserType(id)) return id;
    const std::size_t index = static_cast<std::size_t>(id - kFirstUserType);
    return index < idMap.size() ? idMap[index] : kInvalidType;
  };

  sorted.types.reserve(count);
  for (std::size_t newIndex = 0; newIndex < count; ++newIndex) {
    TypeDef def = schema.types[order[newIndex]];
    def.underlying = remap(def.underlying);
    def.alias_of = remap(def.alias_of);
    def.pointee = remap(def.pointee);

    std::vector<const Field*> fields;
    fields.reserve(def.fields.size());
    for (FieldId fieldId : def.fields) {
      if (fieldId < schema.fields.size()) fields.push_back(&schema.fields[fieldId]);
    }
    std::stable_sort(fields.begin(), fields.end(),
                     [](const Field* left, const Field* right) {
                       if (left->name.empty() != right->name.empty()) {
                         return !left->name.empty();  // anonymous padding last
                       }
                       return left->name < right->name;
                     });

    def.fields.clear();
    for (const Field* field : fields) {
      Field copy = *field;
      copy.type = remap(copy.type);
      def.fields.push_back(static_cast<FieldId>(sorted.fields.size()));
      sorted.fields.push_back(std::move(copy));
    }
    sorted.types.push_back(std::move(def));
  }
  return sorted;
}

}  // namespace astmeta
