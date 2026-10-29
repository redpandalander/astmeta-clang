#include "builtin_formats.hpp"

#include "astmeta/format.hpp"
#include "astmeta/formats/bin.hpp"
#include "astmeta/formats/c_header.hpp"
#include "astmeta/formats/csv.hpp"
#include "astmeta/formats/json.hpp"

namespace astmeta {

void RegisterBuiltinFormats(FormatRegistry& registry) {
  registry.RegisterSerializer(MakeBinWriter());
  registry.RegisterDeserializer(MakeBinReader());
  registry.RegisterSerializer(MakeJsonWriter());
  registry.RegisterDeserializer(MakeJsonReader());
  registry.RegisterSerializer(MakeCHeaderWriter());
  registry.RegisterSerializer(MakeCsvWriter());
}

}  // namespace astmeta
