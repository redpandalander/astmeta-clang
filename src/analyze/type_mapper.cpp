#include "type_mapper.hpp"

#include <cstdint>
#include <string>

namespace astmeta {
namespace {

SourceLoc LocOf(CXCursor cursor) {
  SourceLoc loc;
  CXFile file = nullptr;
  unsigned line = 0;
  unsigned column = 0;
  unsigned offset = 0;
  clang_getExpansionLocation(clang_getCursorLocation(cursor), &file, &line,
                             &column, &offset);
  if (file != nullptr) {
    const CXString name = clang_getFileName(file);
    const char* text = clang_getCString(name);
    if (text != nullptr) loc.file = text;
    clang_disposeString(name);
  }
  loc.line = static_cast<std::uint32_t>(line);
  loc.column = static_cast<std::uint32_t>(column);
  return loc;
}

std::string SpellingOf(CXType type) {
  const CXString spelling = clang_getTypeSpelling(type);
  std::string text(clang_getCString(spelling) != nullptr
                       ? clang_getCString(spelling)
                       : "<unknown>");
  clang_disposeString(spelling);
  return text;
}

Error Unsupported(CXCursor cursor, std::string message) {
  Error error(ErrorCode::InvalidSchema, std::move(message));
  if (!clang_Cursor_isNull(cursor)) error.SetSourceLoc(LocOf(cursor));
  return error;
}

Result<TypeId> MakeBuiltin(CXCursor cursor, TypeKind kind, std::uint8_t bits,
                           IntEncoding encoding) {
  const TypeId id = FindBuiltinShape(kind, bits, encoding);
  if (id == kInvalidType) {
    return Unsupported(cursor, "type mapping failed: no builtin type with " + std::to_string(bits) +
                                   " bits; use fixed-width types from <stdint.h>");
  }
  return id;
}

CXCursor DeclOf(CXType type) { return clang_getTypeDeclaration(type); }

}  // namespace

Result<TypeId> TypeMapper::Map(CXType type, CXCursor decl) const {
  const CXCursor cursor = clang_Cursor_isNull(decl) ? DeclOf(type) : decl;

  switch (type.kind) {
    case CXType_Void:
      return MakeBuiltin(cursor, TypeKind::Void, 0, IntEncoding::Unsigned);
    case CXType_Bool:
      return Unsupported(cursor, "_Bool is not allowed as a member; use uint8_t");
    case CXType_Char_S:
      return MakeBuiltin(cursor, TypeKind::Int, 8, IntEncoding::Signed);
    case CXType_Char_U:
      return MakeBuiltin(cursor, TypeKind::Int, 8, IntEncoding::Unsigned);
    case CXType_SChar:
      return MakeBuiltin(cursor, TypeKind::Int, 8, IntEncoding::Signed);
    case CXType_UChar:
      return MakeBuiltin(cursor, TypeKind::Int, 8, IntEncoding::Unsigned);
    case CXType_Short:
      return MakeBuiltin(cursor, TypeKind::Int, 16, IntEncoding::Signed);
    case CXType_UShort:
      return MakeBuiltin(cursor, TypeKind::Int, 16, IntEncoding::Unsigned);
    case CXType_Int:
      return MakeBuiltin(cursor, TypeKind::Int, 32, IntEncoding::Signed);
    case CXType_UInt:
      return MakeBuiltin(cursor, TypeKind::Int, 32, IntEncoding::Unsigned);
    case CXType_Long:
      return MapLong(type, cursor, false);
    case CXType_ULong:
      return MapLong(type, cursor, true);
    case CXType_LongLong:
      return MapLongLong(type, cursor, false);
    case CXType_ULongLong:
      return MapLongLong(type, cursor, true);
    case CXType_Float:
      return MakeBuiltin(cursor, TypeKind::Float, 32, IntEncoding::Unsigned);
    case CXType_Double:
      return MakeBuiltin(cursor, TypeKind::Float, 64, IntEncoding::Unsigned);
    case CXType_LongDouble:
      return Unsupported(cursor,
                         "long double is not allowed as a member; use double or a fixed-width integer");
    case CXType_Enum: {
      CXCursor enumDecl = DeclOf(type);
      if (clang_Cursor_isNull(enumDecl)) enumDecl = cursor;
      return materializer_.MaterializeEnum(enumDecl);
    }
    case CXType_Record: {
      CXCursor recordDecl = DeclOf(type);
      if (clang_Cursor_isNull(recordDecl)) recordDecl = cursor;
      const enum CXCursorKind kind = clang_getCursorKind(recordDecl);
      if (kind == CXCursor_UnionDecl) {
        return Unsupported(recordDecl,
                           "union is not allowed as a member; use a struct or split out fields");
      }
      if (kind != CXCursor_StructDecl) {
        return Unsupported(recordDecl, "only C struct members are supported; use a C struct definition");
      }
      return materializer_.MaterializeRecord(recordDecl);
    }
    case CXType_Typedef: {
      const CXType canonical = clang_getCanonicalType(type);
      if (canonical.kind == CXType_ConstantArray ||
          canonical.kind == CXType_IncompleteArray) {
        // typedef to array: dimensions are expanded by the field layer; map the element type here.
        return MapElement(canonical, cursor);
      }
      CXCursor typedefDecl = DeclOf(type);
      if (clang_Cursor_isNull(typedefDecl)) typedefDecl = cursor;
      if (clang_getCursorKind(typedefDecl) != CXCursor_TypedefDecl) {
        return Unsupported(cursor, "typedef declaration is missing and cannot be resolved; check that the header is complete");
      }
      return materializer_.MaterializeTypedef(typedefDecl);
    }
    case CXType_Elaborated: {
      const CXType canonical = clang_getCanonicalType(type);
      if (canonical.kind == type.kind) {
        return Unsupported(cursor, "cannot resolve elaborated type: " + SpellingOf(type) +
                                       "; remove redundant struct/enum forward declarations");
      }
      return Map(canonical, cursor);
    }
    case CXType_Attributed: {
      const CXType modified = clang_Type_getModifiedType(type);
      if (modified.kind == type.kind) {
        return Unsupported(cursor, "cannot resolve attributed type: " + SpellingOf(type));
      }
      return Map(modified, cursor);
    }
    case CXType_Pointer:
      return Unsupported(cursor, "pointers are not allowed as members; store the address in a fixed-width integer");
    case CXType_LValueReference:
    case CXType_RValueReference:
      return Unsupported(cursor, "references are not allowed as members");
    case CXType_VariableArray:
      return Unsupported(cursor, "variable-length array (VLA) is not allowed as a member; use a fixed-size array");
    case CXType_ConstantArray:
    case CXType_IncompleteArray:
      return Unsupported(cursor, "arrays must be expanded by the field layer");
    case CXType_Unexposed: {
      const CXType canonical = clang_getCanonicalType(type);
      if (canonical.kind == type.kind) {
        return Unsupported(cursor, "unsupported type: " + SpellingOf(type));
      }
      return Map(canonical, cursor);
    }
    default:
      return Unsupported(cursor, "unsupported type: " + SpellingOf(type) +
                                     " (kind=" +
                                     std::to_string(static_cast<int>(type.kind)) +
                                     ")");
  }
}

Result<TypeId> TypeMapper::MapElement(CXType type, CXCursor decl) const {
  CXType current = type;
  for (int depth = 0; depth < 16; ++depth) {
    switch (current.kind) {
      case CXType_ConstantArray: {
        const int64_t size = clang_getArraySize(current);
        if (size < 0) {
          return Unsupported(clang_Cursor_isNull(decl) ? DeclOf(current) : decl,
                             "array length cannot be determined; use a fixed-size array");
        }
        current = clang_getArrayElementType(current);
        continue;
      }
      case CXType_IncompleteArray:
        return Unsupported(clang_Cursor_isNull(decl) ? DeclOf(current) : decl,
                           "flexible array (T x[]) is not allowed as a member; use a fixed-size array");
      case CXType_Elaborated:
        current = clang_getCanonicalType(current);
        continue;
      case CXType_Typedef: {
        const CXType canonical = clang_getCanonicalType(current);
        if (canonical.kind == CXType_ConstantArray ||
            canonical.kind == CXType_IncompleteArray) {
          current = canonical;
          continue;
        }
        return Map(current, clang_Cursor_isNull(decl) ? DeclOf(current) : decl);
      }
      default:
        return Map(current, clang_Cursor_isNull(decl) ? DeclOf(current) : decl);
    }
  }
  return Unsupported(clang_Cursor_isNull(decl) ? DeclOf(current) : decl,
                     "too many array dimensions");
}

Result<TypeId> TypeMapper::MapLong(CXType type, CXCursor decl,
                                   bool isUnsigned) const {
  const int64_t size = clang_Type_getSizeOf(type);
  const IntEncoding encoding =
      isUnsigned ? IntEncoding::Unsigned : IntEncoding::Signed;
  if (size == 4) {
    return MakeBuiltin(decl, TypeKind::Int, 32, encoding);
  }
  if (size == 8) {
    return MakeBuiltin(decl, TypeKind::Int, 64, encoding);
  }
  return Unsupported(decl, "long width is " + std::to_string(size) +
                               " bytes; only 4 or 8 are allowed. Use int32_t / int64_t");
}

Result<TypeId> TypeMapper::MapLongLong(CXType type, CXCursor decl,
                                       bool isUnsigned) const {
  const int64_t size = clang_Type_getSizeOf(type);
  if (size != 8) {
    return Unsupported(decl, "long long width is " + std::to_string(size) +
                                 " bytes; must be 8. Use int64_t / uint64_t");
  }
  return MakeBuiltin(decl, TypeKind::Int, 64,
                     isUnsigned ? IntEncoding::Unsigned : IntEncoding::Signed);
}

}  // namespace astmeta
