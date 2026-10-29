#include "astmeta/analyze/analyzer.hpp"

#include <clang-c/Index.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "astmeta/version.hpp"
#include "bitfield_collector.hpp"
#include "clang_util.hpp"
#include "pack_scan.hpp"
#include "resource_dir.hpp"
#include "scope_filter.hpp"
#include "type_mapper.hpp"

namespace astmeta {
namespace clang {
namespace {

const char* const kSupportedTargets[] = {
    "x86_64-pc-windows-msvc",
    "i686-pc-windows-msvc",
};

std::string ClangVersionString() {
  const std::string text = ClangString(clang_getClangVersion());
  const std::size_t position = text.find("version ");
  if (position == std::string::npos) return text;
  return text.substr(position + std::strlen("version "));
}

TargetInfo MakeTargetInfo(const std::string& triple) {
  TargetInfo target;
  target.triple = triple;
  target.bitfield_abi = "msvc";
  target.endian = "little";
  target.bit_order = "lsb";
  target.pointer_size = triple.compare(0, 4, "i686") == 0 ? 4 : 8;
  target.char_signed = true;
  target.pack = 1;
  return target;
}

// Follow the typedef chain to see whether the type resolves to an enum.
bool ResolvesToEnum(const Schema& schema, TypeId id) {
  for (int depth = 0; depth < 8; ++depth) {
    const TypeDef* def = schema.type_def(id);
    if (def == nullptr) return false;
    if (def->kind == TypeKind::Enum) return true;
    if (def->kind != TypeKind::Typedef || def->alias_of == kInvalidType) {
      return false;
    }
    id = def->alias_of;
  }
  return false;
}

class ClangAnalyzer final : public Materializer {
 public:
  ClangAnalyzer(const AnalyzerOptions& options, AnalyzeResult* result)
      : options_(options),
        result_(result),
        mapper_(*this),
        filter_(MakeFilterOptions(options)),
        anchorSeen_(options.anchor.empty()) {}

  ~ClangAnalyzer() override {
    if (unit_ != nullptr) clang_disposeTranslationUnit(unit_);
    if (index_ != nullptr) clang_disposeIndex(index_);
  }

  ClangAnalyzer(const ClangAnalyzer&) = delete;
  ClangAnalyzer& operator=(const ClangAnalyzer&) = delete;

  Status Run();

  Result<TypeId> MaterializeRecord(CXCursor decl) override {
    return MaterializeRecordNamed(decl, std::string());
  }
  Result<TypeId> MaterializeTypedef(CXCursor decl) override {
    return MaterializeTypedefCursor(decl);
  }

 private:
  static ScopeFilterOptions MakeFilterOptions(const AnalyzerOptions& options) {
    ScopeFilterOptions filterOptions;
    filterOptions.includeSystemHeaders = options.analyzeAll;
    filterOptions.includeFilter = options.includeFilter;
    return filterOptions;
  }

  bool AnalyzeFile(const std::filesystem::path& file, Error* error);
  Status VisitTopLevel(CXCursor cursor);
  Status VisitMember(CXCursor cursor, TypeId typeId);
  Status CollectField(CXCursor cursor, TypeId typeId);
  Result<TypeId> MaterializeRecordNamed(CXCursor decl,
                                        const std::string& preferredName);
  Result<TypeId> MaterializeEnum(CXCursor decl) override;
  Result<TypeId> MaterializeTypedefCursor(CXCursor decl);
  Result<TypeId> MaterializeDeclDefinition(CXCursor decl);

  std::string MakeUniqueName(const std::string& name, const SourceLoc& loc);
  std::vector<std::string> BuildClangArgs(const std::filesystem::path& file) const;

  AnalyzerOptions options_;
  AnalyzeResult* result_ = nullptr;
  TypeMapper mapper_;
  ScopeFilter filter_;
  CXIndex index_ = nullptr;
  CXTranslationUnit unit_ = nullptr;
  std::filesystem::path resourceDir_;
  bool anchorSeen_ = false;
  std::unordered_map<std::string, TypeId> usrToId_;
  std::unordered_set<std::string> inProgress_;
};

std::string ClangAnalyzer::MakeUniqueName(const std::string& name,
                                          const SourceLoc& loc) {
  std::string uniqueName = name;
  if (uniqueName.empty()) {
    uniqueName = "@anon:" + loc.file + ":" + std::to_string(loc.line) + ":" +
                 std::to_string(loc.column);
  } else if (result_->schema.find(uniqueName) != kInvalidType) {
    uniqueName = loc.file + ":" + std::to_string(loc.line) + ":" +
                 std::to_string(loc.column) + ":" + uniqueName;
  }
  return uniqueName;
}

std::vector<std::string> ClangAnalyzer::BuildClangArgs(
    const std::filesystem::path& file) const {
  (void)file;
  std::vector<std::string> args;
  args.push_back("-x");
  args.push_back("c");
  args.push_back("-std=" + options_.languageStandard);
  args.push_back("--target=" + options_.target);
  args.push_back("-resource-dir");
  args.push_back(resourceDir_.string());
  args.push_back("-fno-color-diagnostics");
  for (const std::filesystem::path& include : options_.includes) {
    args.push_back("-I" + include.string());
  }
  for (const std::string& define : options_.defines) {
    args.push_back("-D" + define);
  }
  for (const std::string& extra : options_.extraArgs) args.push_back(extra);
  return args;
}

Status ClangAnalyzer::Run() {
  if (options_.files.empty()) {
    return MakeError(ErrorCode::Usage, "no input header file");
  }
  if (!IsSupportedTarget(options_.target)) {
    return MakeError(ErrorCode::Usage,
                     "unsupported --target: " + options_.target +
                         "(supported: x86_64-pc-windows-msvc, i686-pc-windows-msvc)");
  }

  // Scan source text before parsing: only pack(1) is accepted.
  const std::vector<PackPragma> pragmas =
      ScanPackPragmas(options_.files, options_.includes);
  if (!pragmas.empty()) {
    const PackPragma& first = pragmas.front();
    Diagnostic diagnostic;
    diagnostic.severity = Severity::Error;
    diagnostic.message = "detected " + std::string(first.text) +
                         "; only pack(1) is allowed. Remove the pragma or pad the members and use pack(1).";
    diagnostic.loc = first.loc;
    result_->diagnostics.push_back(std::move(diagnostic));
    return Status{};
  }

  const Result<std::filesystem::path> resource =
      ResolveResourceDir(options_.resourceDir, ExecutablePath());
  if (!resource) return resource.error();
  resourceDir_ = *resource;

  result_->schema.schema_version_major = kSchemaVersionMajor;
  result_->schema.schema_version_minor = kSchemaVersionMinor;
  result_->schema.generator.name = kGeneratorName;
  result_->schema.generator.version = kGeneratorVersion;
  result_->schema.generator.clang_version = ClangVersionString();
  result_->clangVersion = result_->schema.generator.clang_version;
  result_->schema.target = MakeTargetInfo(options_.target);

  index_ = clang_createIndex(0, 0);
  if (index_ == nullptr) {
    return MakeError(ErrorCode::Internal, "clang_createIndex failed");
  }

  for (const std::filesystem::path& file : options_.files) {
    Error error;
    if (!AnalyzeFile(file, &error)) {
      if (error.code() == ErrorCode::InvalidSchema ||
          error.code() == ErrorCode::InvalidModel) {
        if (!error.message().empty()) {
          Diagnostic diagnostic;
          diagnostic.severity = Severity::Error;
          diagnostic.message = error.message();
          diagnostic.loc = error.source_loc();
          result_->diagnostics.push_back(std::move(diagnostic));
        }
        return Status{};  // stop at the first error; the diagnostic has been recorded
      }
      return error;
    }
  }

  // Empty structs only produce a warning and do not block output; emit after materialization so the name is final.
  for (const TypeDef& def : result_->schema.types) {
    if ((def.kind == TypeKind::Struct || def.kind == TypeKind::Union) &&
        def.fields.empty()) {
      Diagnostic warning;
      warning.severity = Severity::Warning;
      warning.message = "empty struct " + def.name +
                        " has no members; remove it or add members";
      warning.loc = def.loc;
      result_->diagnostics.push_back(std::move(warning));
    }
  }

  const Result<void> validated = result_->schema.validate();
  if (!validated) {
    const Error& error = validated.error();
    Diagnostic diagnostic;
    diagnostic.severity = Severity::Error;
    diagnostic.message = error.message();
    diagnostic.loc = error.source_loc();
    result_->diagnostics.push_back(std::move(diagnostic));
  }
  return Status{};
}

bool ClangAnalyzer::AnalyzeFile(const std::filesystem::path& file,
                             Error* error) {
  const std::vector<std::string> args = BuildClangArgs(file);
  std::vector<const char*> argv;
  argv.reserve(args.size());
  for (const std::string& argument : args) argv.push_back(argument.c_str());

  unit_ = clang_parseTranslationUnit(index_, file.string().c_str(), argv.data(),
                                     static_cast<int>(argv.size()), nullptr, 0,
                                     CXTranslationUnit_None);
  if (unit_ == nullptr) {
    *error = MakeError(ErrorCode::Io, "clang failed to parse input file: " + file.string());
    return false;
  }

  bool hadCompileError = false;
  const unsigned count = clang_getNumDiagnostics(unit_);
  for (unsigned i = 0; i < count; ++i) {
    const CXDiagnostic diagnostic = clang_getDiagnostic(unit_, i);
    const CXDiagnosticSeverity severity = clang_getDiagnosticSeverity(diagnostic);
    if (severity >= CXDiagnostic_Error) {
      hadCompileError = true;
      Diagnostic entry;
      entry.severity = Severity::Error;
      entry.message = ClangString(clang_formatDiagnostic(
          diagnostic, clang_defaultDiagnosticDisplayOptions()));
      CXFile clangFile = nullptr;
      unsigned line = 0;
      unsigned column = 0;
      unsigned offset = 0;
      clang_getExpansionLocation(clang_getDiagnosticLocation(diagnostic),
                                 &clangFile, &line, &column, &offset);
      if (clangFile != nullptr) {
        entry.loc.file = ClangString(clang_getFileName(clangFile));
      }
      entry.loc.line = line;
      entry.loc.column = column;
      result_->diagnostics.push_back(std::move(entry));
    }
    clang_disposeDiagnostic(diagnostic);
  }
  if (hadCompileError) {
    *error = Error(ErrorCode::InvalidModel, std::string());  // diagnostic already recorded
    return false;
  }

  struct VisitContext {
    ClangAnalyzer* self = nullptr;
    Error* error = nullptr;
  };
  VisitContext context{this, error};
  clang_visitChildren(
      clang_getTranslationUnitCursor(unit_),
      [](CXCursor cursor, CXCursor /*parent*/, CXClientData data) {
        auto* visitContext = static_cast<VisitContext*>(data);
        const Status status = visitContext->self->VisitTopLevel(cursor);
        if (!status) {
          *visitContext->error = status.error();
          return CXChildVisit_Break;
        }
        return CXChildVisit_Continue;
      },
      &context);

  clang_disposeTranslationUnit(unit_);
  unit_ = nullptr;
  if (!error->message().empty()) return false;
  return true;
}

Status ClangAnalyzer::VisitTopLevel(CXCursor cursor) {
  const CXCursorKind kind = clang_getCursorKind(cursor);
  const bool isTypeDecl = kind == CXCursor_StructDecl || kind == CXCursor_UnionDecl ||
                          kind == CXCursor_EnumDecl || kind == CXCursor_TypedefDecl;
  if (!isTypeDecl) return Status{};

  // --anchor: start after this typedef.
  if (!anchorSeen_) {
    if (kind == CXCursor_TypedefDecl && CursorSpelling(cursor) == options_.anchor) {
      anchorSeen_ = true;
    }
    return Status{};
  }

  if (!filter_.Accept(CursorFilePath(cursor), IsInSystemHeader(cursor))) {
    return Status{};
  }

  if (kind == CXCursor_TypedefDecl) {
    // typedef to array: dimensions are expanded by the field layer; do not materialize separately.
    const CXType underlying = clang_getTypedefDeclUnderlyingType(cursor);
    const CXType canonical = clang_getCanonicalType(underlying);
    if (canonical.kind == CXType_ConstantArray ||
        canonical.kind == CXType_IncompleteArray) {
      return Status{};
    }
    const Result<TypeId> id = MaterializeTypedefCursor(cursor);
    if (!id) return id.error();
    return Status{};
  }

  if (!clang_isCursorDefinition(cursor)) return Status{};

  // Anonymous records are named by their typedef and not materialized at top level.
  if ((kind == CXCursor_StructDecl || kind == CXCursor_UnionDecl) &&
      clang_Cursor_isAnonymous(cursor) != 0) {
    return Status{};
  }

  if (kind == CXCursor_EnumDecl) {
    const Result<TypeId> id = MaterializeEnum(cursor);
    if (!id) return id.error();
    return Status{};
  }

  const Result<TypeId> id = MaterializeRecord(cursor);
  if (!id) return id.error();
  return Status{};
}

Result<TypeId> ClangAnalyzer::MaterializeRecordNamed(
    CXCursor decl, const std::string& preferredName) {
  CXCursor definition = clang_getCursorDefinition(decl);
  if (!clang_Cursor_isNull(definition)) decl = definition;
  if (clang_Cursor_isNull(decl) || !clang_isCursorDefinition(decl)) {
    return ErrorAt(decl, ErrorCode::InvalidSchema,
                   "incomplete type used by value; complete the struct definition");
  }

  const std::string usr = CursorUsr(decl);
  const auto known = usrToId_.find(usr);
  if (known != usrToId_.end()) {
    // Anonymous records are first named @anon and later renamed by their typedef.
    if (!preferredName.empty()) {
      TypeDef& existing = result_->schema
                              .types[static_cast<std::size_t>(known->second -
                                                              kFirstUserType)];
      if (existing.name.rfind("@anon:", 0) == 0) {
        existing.name = MakeUniqueName(preferredName, existing.loc);
        existing.is_anonymous = false;
      }
    }
    return known->second;
  }
  if (!inProgress_.insert(usr).second) {
    return ErrorAt(decl, ErrorCode::InvalidSchema,
                   "type definition recursively references itself by value; use a fixed-size array or remove the self-reference");
  }

  const CXCursorKind kind = clang_getCursorKind(decl);
  const SourceLoc loc = CursorLoc(decl);
  const std::string spelling = CursorSpelling(decl);

  TypeDef defn;
  defn.name = MakeUniqueName(preferredName.empty() ? spelling : preferredName, loc);
  defn.kind = kind == CXCursor_UnionDecl ? TypeKind::Union : TypeKind::Struct;
  defn.record_kind = kind == CXCursor_UnionDecl ? RecordKind::Union
                                                : RecordKind::Struct;
  defn.is_anonymous = defn.name.rfind("@anon:", 0) == 0;
  defn.is_complete = true;
  defn.loc = loc;

  const TypeId id = result_->schema.AddType(std::move(defn));
  usrToId_[usr] = id;
  const std::size_t index = static_cast<std::size_t>(id - kFirstUserType);

  struct MemberContext {
    ClangAnalyzer* self = nullptr;
    TypeId typeId = kInvalidType;
    Error* error = nullptr;
  };
  MemberContext context{this, id, nullptr};
  Error memberError;
  context.error = &memberError;
  clang_visitChildren(
      decl,
      [](CXCursor cursor, CXCursor /*parent*/, CXClientData data) {
        auto* memberContext = static_cast<MemberContext*>(data);
        const Status status =
            memberContext->self->VisitMember(cursor, memberContext->typeId);
        if (!status) {
          *memberContext->error = status.error();
          return CXChildVisit_Break;
        }
        return CXChildVisit_Continue;
      },
      &context);
  if (!memberError.message().empty()) {
    inProgress_.erase(usr);
    return memberError;
  }

  const CXType recordType = clang_getCursorType(decl);
  const long long size = clang_Type_getSizeOf(recordType);
  const long long align = clang_Type_getAlignOf(recordType);
  if (size < 0 || align < 0) {
    inProgress_.erase(usr);
    return ErrorAt(decl, ErrorCode::InvalidSchema,
                   "type " + defn.name + " is incomplete; cannot get its size. Complete the struct definition");
  }
  if (align != 1) {
    inProgress_.erase(usr);
    return ErrorAt(decl, ErrorCode::InvalidSchema,
                   defn.name + " has alignof=" + std::to_string(align) +
                       ", must be 1. Wrap it with #pragma pack(1) and pad all members");
  }
  result_->schema.types[index].size = static_cast<std::uint32_t>(size);
  result_->schema.types[index].align = static_cast<std::uint32_t>(align);

  inProgress_.erase(usr);
  return id;
}

Status ClangAnalyzer::VisitMember(CXCursor cursor, TypeId typeId) {
  const CXCursorKind kind = clang_getCursorKind(cursor);
  if (kind == CXCursor_FieldDecl) return CollectField(cursor, typeId);
  if (kind == CXCursor_StructDecl || kind == CXCursor_UnionDecl) {
    // Anonymous struct/union members are not allowed.
    return ErrorAt(cursor, ErrorCode::InvalidSchema,
                   "anonymous struct/union members are not allowed; name the member or split it into a separate struct");
  }
  return Status{};
}

Status ClangAnalyzer::CollectField(CXCursor cursor, TypeId typeId) {
  Field field;
  field.loc = CursorLoc(cursor);
  field.name = CursorSpelling(cursor);

  const CXType declared = clang_getCursorType(cursor);
  CXType arrayView = declared;
  if (arrayView.kind == CXType_Typedef) {
    const CXType canonical = clang_getCanonicalType(arrayView);
    if (canonical.kind == CXType_ConstantArray ||
        canonical.kind == CXType_IncompleteArray) {
      arrayView = canonical;
    }
  }
  const Result<std::vector<std::uint32_t>> dims =
      CollectArrayDims(arrayView, cursor);
  if (!dims) return dims.error();
  field.array_dims = *dims;

  const Result<TypeId> mapped = mapper_.MapElement(declared, cursor);
  if (!mapped) return mapped.error();
  field.type = *mapped;

  // Enums may be standalone types but cannot appear as members.
  if (ResolvesToEnum(result_->schema, field.type)) {
    return ErrorAt(cursor, ErrorCode::InvalidSchema,
                   "enum is not allowed as a member; use uintN_t plus constants");
  }

  if (clang_Cursor_isBitField(cursor) != 0) {
    const Result<BitfieldInfo> info = CollectBitfield(cursor);
    if (!info) return info.error();
    field.bit_offset = info->bitOffset;
    field.bit_width = info->bitWidth;
    field.is_padding = HasEmptyName(cursor);
    if (field.is_padding) field.name.clear();
  } else {
    const Result<std::uint32_t> offset = CollectByteOffset(cursor);
    if (!offset) return offset.error();
    field.offset = *offset;
  }

  const FieldId fieldId = result_->schema.AddField(std::move(field));
  result_->schema.types[static_cast<std::size_t>(typeId - kFirstUserType)]
      .fields.push_back(fieldId);
  return Status{};
}

Result<TypeId> ClangAnalyzer::MaterializeEnum(CXCursor decl) {
  const std::string usr = CursorUsr(decl);
  const auto known = usrToId_.find(usr);
  if (known != usrToId_.end()) return known->second;

  const SourceLoc loc = CursorLoc(decl);
  TypeDef defn;
  defn.name = MakeUniqueName(CursorSpelling(decl), loc);
  defn.kind = TypeKind::Enum;
  defn.loc = loc;

  const CXType underlying = clang_getEnumDeclIntegerType(decl);
  const Result<TypeId> mapped = mapper_.Map(underlying, decl);
  if (!mapped) return mapped.error();
  defn.underlying = *mapped;

  const CXType enumType = clang_getCursorType(decl);
  const long long size = clang_Type_getSizeOf(enumType);
  const long long align = clang_Type_getAlignOf(enumType);
  defn.size = size > 0 ? static_cast<std::uint32_t>(size) : 0;
  defn.align = align > 0 ? static_cast<std::uint32_t>(align) : 0;

  struct EnumContext {
    std::vector<EnumItem>* items = nullptr;
  };
  EnumContext context{&defn.enumerators};
  clang_visitChildren(
      decl,
      [](CXCursor cursor, CXCursor /*parent*/, CXClientData data) {
        auto* enumContext = static_cast<EnumContext*>(data);
        if (clang_getCursorKind(cursor) != CXCursor_EnumConstantDecl) {
          return CXChildVisit_Continue;
        }
        EnumItem item;
        item.name = CursorSpelling(cursor);
        item.value = clang_getEnumConstantDeclValue(cursor);
        enumContext->items->push_back(std::move(item));
        return CXChildVisit_Continue;
      },
      &context);

  const TypeId id = result_->schema.AddType(std::move(defn));
  usrToId_[usr] = id;
  return id;
}

Result<TypeId> ClangAnalyzer::MaterializeTypedefCursor(CXCursor decl) {
  const std::string usr = CursorUsr(decl);
  const auto known = usrToId_.find(usr);
  if (known != usrToId_.end()) return known->second;

  const std::string spelling = CursorSpelling(decl);
  const CXType underlying = clang_getTypedefDeclUnderlyingType(decl);
  const Result<TypeId> alias = mapper_.Map(underlying, decl);
  if (!alias) return alias.error();

  // typedef struct { ... } X; or typedef enum { ... } X; names the anonymous type X directly.
  // No separate typedef entry is created; typedef struct S X; still produces TypeDef{alias_of}.
  const TypeDef* aliasDef = result_->schema.type_def(*alias);
  if (aliasDef != nullptr &&
      (aliasDef->kind == TypeKind::Struct || aliasDef->kind == TypeKind::Union ||
       aliasDef->kind == TypeKind::Enum)) {
    const bool anonymousName = aliasDef->name.rfind("@anon:", 0) == 0;
    if (aliasDef->name == spelling) {
      usrToId_[usr] = *alias;
      return *alias;
    }
    if (anonymousName) {
      TypeDef& record = result_->schema
                            .types[static_cast<std::size_t>(*alias - kFirstUserType)];
      record.name = MakeUniqueName(spelling, record.loc);
      record.is_anonymous = false;
      usrToId_[usr] = *alias;
      return *alias;
    }
  }

  const SourceLoc loc = CursorLoc(decl);
  TypeDef defn;
  defn.name = MakeUniqueName(spelling, loc);
  defn.kind = TypeKind::Typedef;
  defn.loc = loc;
  defn.alias_of = *alias;

  const CXType typedefType = clang_getCursorType(decl);
  const long long size = clang_Type_getSizeOf(typedefType);
  const long long align = clang_Type_getAlignOf(typedefType);
  defn.size = size > 0 ? static_cast<std::uint32_t>(size) : 0;
  defn.align = align > 0 ? static_cast<std::uint32_t>(align) : 1;

  const TypeId id = result_->schema.AddType(std::move(defn));
  usrToId_[usr] = id;
  return id;
}

}  // namespace

bool IsSupportedTarget(std::string_view target) {
  for (const char* supported : kSupportedTargets) {
    if (target == supported) return true;
  }
  return false;
}

std::vector<std::string> SupportedTargets() {
  std::vector<std::string> targets;
  for (const char* supported : kSupportedTargets) targets.emplace_back(supported);
  return targets;
}

bool HasErrors(const std::vector<Diagnostic>& diagnostics) {
  for (const Diagnostic& diagnostic : diagnostics) {
    if (diagnostic.IsError()) return true;
  }
  return false;
}

Result<AnalyzeResult> Analyze(const AnalyzerOptions& options) {
  AnalyzeResult result;
  ClangAnalyzer analyzer(options, &result);
  const Status status = analyzer.Run();
  if (!status) return status.error();
  return result;
}

}  // namespace clang
}  // namespace astmeta
