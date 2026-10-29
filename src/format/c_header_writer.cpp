#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

#include "astmeta/format.hpp"
#include "astmeta/formats/c_header.hpp"
#include "astmeta/schema_sort.hpp"
#include "astmeta/version.hpp"

namespace astmeta {
namespace {

std::string UpperSnake(std::string_view text) {
  std::string out;
  out.reserve(text.size());
  for (char c : text) {
    if (c >= 'a' && c <= 'z') {
      out.push_back(static_cast<char>(c - 'a' + 'A'));
    } else if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) {
      out.push_back(c);
    } else {
      out.push_back('_');
    }
  }
  return out;
}

std::string LowerSnake(std::string_view text) {
  std::string out;
  out.reserve(text.size());
  for (char c : text) {
    if (c >= 'A' && c <= 'Z') {
      out.push_back(static_cast<char>(c - 'A' + 'a'));
    } else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
      out.push_back(c);
    } else {
      out.push_back('_');
    }
  }
  return out;
}

std::string UIntTypeName(std::uint32_t bytes) {
  switch (bytes) {
    case 1: return "uint8_t";
    case 2: return "uint16_t";
    case 4: return "uint32_t";
    case 8: return "uint64_t";
    default: return "uint8_t";
  }
}

std::string ScalarTypeName(const BuiltinInfo& info) {
  return std::string(info.name);
}

// Resolve the typedef chain to a built-in type.
const BuiltinInfo* ResolveBuiltin(const Schema& schema, TypeId id) {
  TypeId current = id;
  for (int depth = 0; depth < 8; ++depth) {
    if (const BuiltinInfo* info = builtin_info(current)) return info;
    const TypeDef* def = schema.type_def(current);
    if (def == nullptr || def->kind != TypeKind::Typedef ||
        def->alias_of == kInvalidType) {
      return nullptr;
    }
    current = def->alias_of;
  }
  return nullptr;
}

std::uint32_t ElementBytes(const Schema& schema, TypeId id) {
  if (const BuiltinInfo* info = ResolveBuiltin(schema, id)) {
    return static_cast<std::uint32_t>((info->scalar_bits + 7u) / 8u);
  }
  const TypeDef* def = schema.type_def(id);
  return def != nullptr ? def->size : 0;
}

// Build a byte-sequence expression; indexOf(k) yields the index expression for byte k.
template <typename IndexFn>
std::string AssembleBytes(std::uint32_t bytes, bool bigEndian, IndexFn indexOf) {
  const std::string castType = UIntTypeName(bytes);
  std::string expression;
  for (std::uint32_t k = 0; k < bytes; ++k) {
    const std::uint32_t shift = bigEndian ? (bytes - 1 - k) * 8 : k * 8;
    std::string term = "((" + castType + ")((const uint8_t*)(p))[" + indexOf(k) + "])";
    if (shift != 0) term += " << " + std::to_string(shift);
    if (!expression.empty()) expression += " | ";
    expression += term;
  }
  return expression;
}

std::string FieldComment(const Field& field, const std::string& typeName) {
  std::string comment = "/* ";
  if (!field.name.empty()) {
    comment += field.name;
  } else {
    comment += "<padding>";
  }
  comment += " : ";
  comment += typeName;
  if (!field.array_dims.empty()) {
    comment += "[";
    for (std::size_t i = 0; i < field.array_dims.size(); ++i) {
      if (i != 0) comment += "x";
      comment += std::to_string(field.array_dims[i]);
    }
    comment += "]";
  }
  if (field.IsBitfield()) {
    comment += " @ bit" + std::to_string(field.bit_offset) + ".." +
               std::to_string(field.bit_offset + field.bit_width);
  } else {
    comment += " @ byte" + std::to_string(field.offset);
  }
  comment += " */";
  return comment;
}

std::string HexMask(std::uint64_t value) {
  char buffer[32];
  std::snprintf(buffer, sizeof(buffer), "0x%llXull",
                static_cast<unsigned long long>(value));
  return buffer;
}

void EmitScalarMacro(std::string& out, const std::string& macroName,
                     const std::string& cType, std::uint32_t byteOffset,
                     std::uint32_t bytes, bool isArray, std::uint32_t stride) {
  const auto indexOf = [&](std::uint32_t k) {
    if (isArray) {
      return "(" + std::to_string(byteOffset) + " + (i) * " +
             std::to_string(stride) + " + " + std::to_string(k) + ")";
    }
    return std::to_string(byteOffset + k);
  };
  const std::string parameters = isArray ? "p, i" : "p";

  if (bytes == 1) {
    out += "#define " + macroName + "(" + parameters + ") ((" + cType +
           ")((const uint8_t*)(p))[" + indexOf(0) + "])\n";
    return;
  }

  out += "#if defined(ASTMETA_PAYLOAD_BYTE_ORDER) && (ASTMETA_PAYLOAD_BYTE_ORDER == 1)\n";
  out += "#define " + macroName + "(" + parameters + ") ((" + cType + ")(" +
         AssembleBytes(bytes, true, indexOf) + "))\n";
  out += "#else\n";
  out += "#define " + macroName + "(" + parameters + ") ((" + cType + ")(" +
         AssembleBytes(bytes, false, indexOf) + "))\n";
  out += "#endif\n";
}

void EmitBitfieldMacro(std::string& out, const std::string& macroName,
                       const std::string& cType, const Field& field) {
  const std::uint32_t byteIndex = field.bit_offset / 8;
  const std::uint32_t shift = field.bit_offset % 8;
  const std::uint32_t width = field.bit_width;
  const std::uint64_t mask = (1ull << width) - 1ull;

  out += "#define " + macroName + "(p) ((" + cType +
         ")((((const uint8_t*)(p))[" + std::to_string(byteIndex) + "] >> " +
         std::to_string(shift) + ") & " + HexMask(mask) + "))\n";
}

// Cross-byte bitfields and floats use static inline functions to avoid UB and multi-statement macros.
void EmitBitfieldFunction(std::string& out, const std::string& functionName,
                          const std::string& cType, const Field& field,
                          bool isSigned) {
  const std::uint32_t firstByte = field.bit_offset / 8;
  const std::uint32_t shift = field.bit_offset % 8;
  const std::uint32_t width = field.bit_width;
  const std::uint32_t bytes = (shift + width + 7) / 8;
  const std::uint64_t mask = (1ull << width) - 1ull;

  out += "static inline " + cType + " " + functionName + "(const uint8_t* p) {\n";
  out += "  const uint8_t* q = p + " + std::to_string(firstByte) + ";\n";
  out += "  uint64_t raw = 0;\n";
  for (std::uint32_t k = 0; k < bytes; ++k) {
    out += "  raw |= (uint64_t)q[" + std::to_string(k) + "]";
    if (k != 0) out += " << " + std::to_string(k * 8);
    out += ";\n";
  }
  out += "  raw = (raw >> " + std::to_string(shift) + ") & " + HexMask(mask) +
         ";\n";
  if (isSigned) {
    const std::uint64_t signBit = 1ull << (width - 1);
    out += "  if ((raw & " + HexMask(signBit) + ") != 0) {\n";
    out += "    raw |= ~" + HexMask(mask) + ";\n";
    out += "  }\n";
  }
  out += "  return (" + cType + ")raw;\n";
  out += "}\n";
}

void EmitFloatFunction(std::string& out, const std::string& functionName,
                       const Field& field, std::uint32_t bytes, bool isArray,
                       std::uint32_t stride) {
  const std::string cType = bytes == 4 ? "float" : "double";
  const std::string bitsType = bytes == 4 ? "uint32_t" : "uint64_t";
  const auto indexOf = [&](std::uint32_t k) {
    if (isArray) {
      return "(" + std::to_string(field.offset) + " + (i) * " +
             std::to_string(stride) + " + " + std::to_string(k) + ")";
    }
    return std::to_string(field.offset + k);
  };

  out += "static inline " + cType + " " + functionName + "(const uint8_t* p";
  if (isArray) out += ", uint32_t i";
  out += ") {\n";
  out += "#if defined(ASTMETA_PAYLOAD_BYTE_ORDER) && (ASTMETA_PAYLOAD_BYTE_ORDER == 1)\n";
  out += "  " + bitsType + " bits = " + AssembleBytes(bytes, true, indexOf) + ";\n";
  out += "#else\n";
  out += "  " + bitsType + " bits = " + AssembleBytes(bytes, false, indexOf) + ";\n";
  out += "#endif\n";
  out += "  " + cType + " value;\n";
  out += "  memcpy(&value, &bits, sizeof(value));\n";
  out += "  return value;\n";
  out += "}\n";
}

std::uint64_t Fnv1a(std::string_view text) {
  std::uint64_t hash = 1469598103934665603ull;
  for (char c : text) {
    hash ^= static_cast<std::uint64_t>(static_cast<unsigned char>(c));
    hash *= 1099511628211ull;
  }
  return hash;
}

class CHeaderWriter final : public ISerializer {
 public:
  std::string_view name() const override { return "c-header"; }
  std::string_view extension() const override { return kCHeaderExtension; }
  Status Write(const Schema& schema, ByteSink& sink,
               const FormatOptions& options) const override;
};

Status CHeaderWriter::Write(const Schema& schema, ByteSink& sink,
                            const FormatOptions& options) const {
  if (options.stable_order) {
    FormatOptions normalized = options;
    normalized.stable_order = false;
    return Write(SortedSchema(schema), sink, normalized);
  }
  std::string out;
  out += "/* ASTMETA_GENERATED - generated by astmeta " + std::string(kGeneratorVersion) +
         ", do not edit */\n";

  std::string guardSeed;
  for (const TypeDef& def : schema.types) guardSeed += def.name;
  std::string guard = "ASTMETA_GENERATED_";
  {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%016llX",
                  static_cast<unsigned long long>(Fnv1a(guardSeed)));
    guard += buffer;
  }
  guard += "_H";
  out += "#ifndef " + guard + "\n#define " + guard + "\n\n";
  out += "#include <stdint.h>\n";

  bool needsMemcpy = false;
  for (const TypeDef& def : schema.types) {
    for (FieldId fieldId : def.fields) {
      if (fieldId >= schema.fields.size()) continue;
      const Field& field = schema.fields[fieldId];
      const BuiltinInfo* info = ResolveBuiltin(schema, field.type);
      if (info != nullptr && info->kind == TypeKind::Float) needsMemcpy = true;
    }
  }
  if (needsMemcpy) out += "#include <string.h>\n";
  out += "\n";

  for (const TypeDef& def : schema.types) {
    if (def.kind != TypeKind::Struct && def.kind != TypeKind::Union) continue;
    const std::string typeUpper = UpperSnake(def.name);
    const std::string typeLower = LowerSnake(def.name);

    out += "/* " + def.name + " : " +
           (def.kind == TypeKind::Union ? "union" : "struct") + " (packed, sizeof=" +
           std::to_string(def.size) + ") */\n";
    out += "#define " + typeUpper + "_SIZE " + std::to_string(def.size) + "\n";

    for (FieldId fieldId : def.fields) {
      if (fieldId >= schema.fields.size()) continue;
      const Field& field = schema.fields[fieldId];
      if (field.name.empty()) continue;  // anonymous padding: consumers skip it

      const BuiltinInfo* info = ResolveBuiltin(schema, field.type);
      const TypeDef* fieldType = schema.type_def(field.type);
      std::string typeName = info != nullptr
                                 ? std::string(info->name)
                                 : (fieldType != nullptr ? fieldType->name
                                                         : std::string("unknown"));
      out += "\n" + FieldComment(field, typeName) + "\n";

      if (info == nullptr) {
        out += "/* record/non-scalar type: no accessor generated; use the subtype macros separately */\n";
        continue;
      }
      if (info->kind != TypeKind::Int && info->kind != TypeKind::Char &&
          info->kind != TypeKind::Float) {
        out += "/* non-scalar type: no accessor generated */\n";
        continue;
      }

      const std::uint32_t bytes =
          static_cast<std::uint32_t>((info->scalar_bits + 7u) / 8u);
      const std::uint32_t stride = ElementBytes(schema, field.type);
      const bool isArray = !field.array_dims.empty();

      if (info->kind == TypeKind::Float) {
        EmitFloatFunction(out, typeLower + "_" + LowerSnake(field.name), field,
                          bytes, isArray, stride);
        continue;
      }

      const std::string cType = ScalarTypeName(*info);
      if (field.IsBitfield()) {
        if (field.bit_offset % 8 + field.bit_width <= 8 && field.bit_width <= 8 &&
            info->int_encoding != IntEncoding::Signed) {
          EmitBitfieldMacro(out, typeUpper + "_" + UpperSnake(field.name), cType,
                            field);
        } else {
          const bool isSigned =
              info->int_encoding == IntEncoding::Signed;
          EmitBitfieldFunction(out, typeLower + "_" + LowerSnake(field.name),
                               isSigned ? "int32_t" : "uint32_t", field,
                               isSigned);
        }
        continue;
      }

      EmitScalarMacro(out, typeUpper + "_" + UpperSnake(field.name), cType,
                      field.offset, bytes == 0 ? 1 : bytes, isArray, stride);
    }
    out += "\n";
  }

  out += "\n#endif /* " + guard + " */\n";

  sink.Write(out.data(), out.size());
  return Status{};
}

}  // namespace

std::unique_ptr<ISerializer> MakeCHeaderWriter() {
  return std::unique_ptr<ISerializer>(new CHeaderWriter());
}

}  // namespace astmeta
