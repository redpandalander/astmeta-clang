#ifndef ASTMETA_PAYLOAD_JSON_HPP
#define ASTMETA_PAYLOAD_JSON_HPP

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "astmeta/model.hpp"
#include "astmeta/result.hpp"

namespace astmeta {

// Options for decoding a payload blob into JSON according to a Schema.
struct PayloadJsonOptions {
  bool pretty = true;  // indent with two spaces
  // When true, all 1-D arrays of 1-byte integers are emitted as
  // NUL-terminated JSON strings instead of arrays of numbers.
  bool char_arrays_as_strings = false;
  // Marks specific fields as strings. A bare name ("person_name") matches any
  // record, a dotted path ("class_teacher.person_name") matches exactly.
  // Array indices do not appear in paths, so "students.person_name" matches
  // person_name in every student element.
  std::vector<std::string> string_paths;
};

// Serialize a payload buffer as JSON using a schema type.
// - Records become JSON objects, arrays become JSON arrays, bit-fields become
//   numbers, and anonymous padding fields are skipped.
// - Numbers are emitted as JSON numbers; non-finite floats become strings
//   ("NaN", "Infinity", "-Infinity").
// Returns Truncated when the payload is smaller than the type needs.
Result<std::string> PayloadToJson(const Schema& schema, ByteRange payload,
                                  std::string_view type_name,
                                  const PayloadJsonOptions& options = {});
Result<std::string> PayloadToJson(const Schema& schema, ByteRange payload,
                                  TypeId type,
                                  const PayloadJsonOptions& options = {});

}  // namespace astmeta

#endif /* ASTMETA_PAYLOAD_JSON_HPP */
