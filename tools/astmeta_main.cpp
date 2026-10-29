#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "astmeta/analyze/analyzer.hpp"
#include "astmeta/format.hpp"
#include "astmeta/payload_json.hpp"
#include "astmeta/reflect.hpp"
#include "astmeta/version.hpp"

namespace {

// Maps error codes to process exit codes.
int ExitCodeFor(astmeta::ErrorCode code) {
  switch (code) {
    case astmeta::ErrorCode::Ok: return 0;
    case astmeta::ErrorCode::Usage: return 1;
    case astmeta::ErrorCode::Io: return 2;
    case astmeta::ErrorCode::InvalidSchema:
    case astmeta::ErrorCode::InvalidModel: return 3;
    case astmeta::ErrorCode::FormatMismatch:
    case astmeta::ErrorCode::UnsupportedVersion: return 4;
    case astmeta::ErrorCode::Corrupt:
    case astmeta::ErrorCode::Truncated:
    case astmeta::ErrorCode::CrcMismatch: return 5;
    case astmeta::ErrorCode::Internal: return 70;
  }
  return 70;
}

const char* ExtensionForFormat(const std::string& format) {
  if (format == "json") return ".json";
  if (format == "c-header") return ".h";
  if (format == "csv") return ".csv";
  return ".bin";
}

void PrintUsage() {
  std::cout
      << "astmeta " << ASTMETA_VERSION_STRING << " - struct metadata tool\n"
      << "\n"
      << "Usage:\n"
      << "  astmeta analyse <header...> [-o out] [--format=bin|json|c-header|csv]\n"
      << "                  [-I dir]... [-D name[=v]]... [--std=c11]\n"
      << "                  [--target=TRIPLE] [--resource-dir=DIR]\n"
      << "                  [--anchor=NAME | --all] [--include-filter=GLOB]\n"
      << "                  [--Werror] [--with-source] [--sort-output] [--verbose]\n"
      << "  astmeta dump <file> [--format=auto|bin|json] [--profile=model|tree]\n"
      << "                  [--out PATH] [--pretty|--compact] [--verify] [--stats]\n"
      << "  astmeta convert <in> <out> [--format=...]\n"
      << "  astmeta verify <file> [--static] [--probe]\n"
      << "  astmeta decode <meta> <payload> [--type NAME] [-o out]\n"
      << "                 [--pretty|--compact] [--strings|--numbers]\n"
      << "                 [--string PATH]... [--list-types]\n"
      << "  astmeta info\n"
      << "\n"
      << "Exit codes: 0 success / 1 bad arguments / 2 input unreadable /\n"
      << "  3 invalid schema / 4 unsupported format or version / 5 corrupt data / 70 internal error\n";
}

void PrintAnalyseUsage() {
  std::cout
      << "Usage: astmeta analyse <header...> [options]\n"
      << "\n"
      << "  -o, --out PATH          output path; defaults to <first input stem><extension>\n"
      << "  --format FMT            bin (default) / json / c-header / csv\n"
      << "  -I DIR, -D NAME[=V]     include directories and macros passed to clang\n"
      << "  --std STD               language standard, default c11\n"
      << "  --target TRIPLE         default x86_64-pc-windows-msvc\n"
      << "  --resource-dir DIR      clang builtin header directory; defaults to a\n"
      << "                          path derived from the executable\n"
      << "  --anchor NAME           start analysis after this typedef\n"
      << "  --all                   also analyze system headers\n"
      << "  --include-filter GLOB   keep only declarations whose path matches\n"
      << "  --Werror                treat warnings as errors (exit code 3)\n"
      << "  --with-source           write source locations into the metadata file\n"
      << "  --sort-output           sort output by name (easier to diff)\n"
      << "  --verbose               print clang version, target and statistics\n";
}

struct AnalyseArgs {
  std::vector<std::filesystem::path> files;
  std::vector<std::filesystem::path> includes;
  std::vector<std::string> defines;
  std::string languageStandard = "c11";
  std::string target = "x86_64-pc-windows-msvc";
  std::string resourceDir;
  std::string anchor;
  std::string includeFilter;
  std::filesystem::path output;
  std::string format = "bin";
  bool analyzeAll = false;
  bool warningsAsErrors = false;
  bool withSource = false;
  bool sortOutput = false;
  bool verbose = false;
  bool help = false;
};

bool NextValue(int argc, char** argv, int* index, std::string* value) {
  if (*index + 1 >= argc) return false;
  ++*index;
  *value = argv[*index];
  return true;
}

// Parses the arguments of the analyse subcommand. Returns false on a bad
// argument (the reason has already been printed).
bool ParseAnalyseArgs(int argc, char** argv, AnalyseArgs* args) {
  for (int i = 0; i < argc; ++i) {
    const std::string argument = argv[i];
    std::string value;

    if (argument == "-o" || argument == "--out") {
      if (!NextValue(argc, argv, &i, &value)) {
        std::cerr << "missing value for " << argument << "\n";
        return false;
      }
      args->output = value;
    } else if (argument == "--format") {
      if (!NextValue(argc, argv, &i, &value)) {
        std::cerr << "missing value for --format\n";
        return false;
      }
      args->format = value;
    } else if (argument.rfind("--format=", 0) == 0) {
      args->format = argument.substr(std::strlen("--format="));
    } else if (argument == "-I") {
      if (!NextValue(argc, argv, &i, &value)) {
        std::cerr << "missing value for -I\n";
        return false;
      }
      args->includes.emplace_back(value);
    } else if (argument.rfind("-I", 0) == 0 && argument.size() > 2) {
      args->includes.emplace_back(argument.substr(2));
    } else if (argument == "-D") {
      if (!NextValue(argc, argv, &i, &value)) {
        std::cerr << "missing value for -D\n";
        return false;
      }
      args->defines.push_back(value);
    } else if (argument.rfind("-D", 0) == 0 && argument.size() > 2) {
      args->defines.push_back(argument.substr(2));
    } else if (argument == "--std") {
      if (!NextValue(argc, argv, &i, &value)) return false;
      args->languageStandard = value;
    } else if (argument.rfind("--std=", 0) == 0) {
      args->languageStandard = argument.substr(std::strlen("--std="));
    } else if (argument == "--target") {
      if (!NextValue(argc, argv, &i, &value)) return false;
      args->target = value;
    } else if (argument.rfind("--target=", 0) == 0) {
      args->target = argument.substr(std::strlen("--target="));
    } else if (argument == "--resource-dir") {
      if (!NextValue(argc, argv, &i, &value)) return false;
      args->resourceDir = value;
    } else if (argument.rfind("--resource-dir=", 0) == 0) {
      args->resourceDir = argument.substr(std::strlen("--resource-dir="));
    } else if (argument == "--anchor") {
      if (!NextValue(argc, argv, &i, &value)) return false;
      args->anchor = value;
    } else if (argument.rfind("--anchor=", 0) == 0) {
      args->anchor = argument.substr(std::strlen("--anchor="));
    } else if (argument == "--include-filter") {
      if (!NextValue(argc, argv, &i, &value)) return false;
      args->includeFilter = value;
    } else if (argument.rfind("--include-filter=", 0) == 0) {
      args->includeFilter = argument.substr(std::strlen("--include-filter="));
    } else if (argument == "--all") {
      args->analyzeAll = true;
    } else if (argument == "--Werror") {
      args->warningsAsErrors = true;
    } else if (argument == "--with-source") {
      args->withSource = true;
    } else if (argument == "--sort-output") {
      args->sortOutput = true;
    } else if (argument == "--verbose") {
      args->verbose = true;
    } else if (argument == "-h" || argument == "--help") {
      args->help = true;
    } else if (argument.size() > 1 && argument[0] == '-') {
      std::cerr << "unknown option: " << argument << "\n";
      return false;
    } else {
      args->files.emplace_back(argument);
    }
  }
  return true;
}

int RunAnalyse(int argc, char** argv) {  AnalyseArgs args;
  if (!ParseAnalyseArgs(argc, argv, &args)) {
    PrintAnalyseUsage();
    return 1;
  }
  if (args.help) {
    PrintAnalyseUsage();
    return 0;
  }
  if (args.files.empty()) {
    std::cerr << "missing input header\n";
    PrintAnalyseUsage();
    return 1;
  }

  astmeta::clang::AnalyzerOptions options;
  options.files = args.files;
  options.includes = args.includes;
  options.defines = args.defines;
  options.languageStandard = args.languageStandard;
  options.target = args.target;
  options.resourceDir = args.resourceDir;
  options.analyzeAll = args.analyzeAll;
  options.anchor = args.anchor;
  options.includeFilter = args.includeFilter;
  options.warningsAsErrors = args.warningsAsErrors;

  const astmeta::Result<astmeta::clang::AnalyzeResult> analyzed =
      astmeta::clang::Analyze(options);
  if (!analyzed.ok()) {
    std::cerr << analyzed.error().ToString() << "\n";
    return ExitCodeFor(analyzed.error().code());
  }

  const astmeta::clang::AnalyzeResult& result = *analyzed;
  bool failed = false;
  for (const astmeta::Diagnostic& diagnostic : result.diagnostics) {
    const bool isError =
        diagnostic.IsError() ||
        (args.warningsAsErrors && diagnostic.severity == astmeta::Severity::Warning);
    std::cerr << astmeta::FormatDiagnostic(diagnostic) << "\n";
    if (isError) failed = true;
  }
  if (failed) return 3;

  if (args.verbose) {
    std::cerr << "clang " << result.clangVersion << "\n"
              << "target " << result.schema.target.triple
              << " (pointer " << static_cast<int>(result.schema.target.pointer_size)
              << "B, " << result.schema.target.bitfield_abi << " bitfields)\n"
              << "types " << result.schema.types.size() << ", fields "
              << result.schema.fields.size() << "\n";
  }

  std::filesystem::path outputPath = args.output;
  if (outputPath.empty()) {
    outputPath = args.files.front().stem().string() + ExtensionForFormat(args.format);
  }

  astmeta::FormatOptions formatOptions;
  formatOptions.pretty = args.format == "json";
  formatOptions.with_source = args.withSource;
  formatOptions.stable_order = args.sortOutput;

  const astmeta::Status saved =
      astmeta::Save(result.schema, outputPath, args.format, formatOptions);
  if (!saved.ok()) {
    std::cerr << saved.error().ToString() << "\n";
    return ExitCodeFor(saved.error().code());
  }
  std::cout << "wrote " << outputPath.string() << "\n";
  return 0;
}

// ---------------------------------------------------------------- dump

int RunDump(int argc, char** argv) {
  std::string file;
  std::string format = "auto";
  std::string profile = "model";
  std::string outPath;
  bool pretty = true;
  bool verify = false;
  bool stats = false;
  bool dumpBitsMsb = false;

  for (int i = 0; i < argc; ++i) {
    const std::string argument = argv[i];
    std::string value;
    if (argument == "--format") {
      if (!NextValue(argc, argv, &i, &value)) return 1;
      format = value;
    } else if (argument.rfind("--format=", 0) == 0) {
      format = argument.substr(std::strlen("--format="));
    } else if (argument == "--profile") {
      if (!NextValue(argc, argv, &i, &value)) return 1;
      profile = value;
    } else if (argument.rfind("--profile=", 0) == 0) {
      profile = argument.substr(std::strlen("--profile="));
    } else if (argument == "--out" || argument == "-o") {
      if (!NextValue(argc, argv, &i, &value)) return 1;
      outPath = value;
    } else if (argument == "--pretty") {
      pretty = true;
    } else if (argument == "--compact") {
      pretty = false;
    } else if (argument == "--verify") {
      verify = true;
    } else if (argument == "--stats") {
      stats = true;
    } else if (argument == "--dump-bits") {
      if (!NextValue(argc, argv, &i, &value)) return 1;
      if (value == "msb") {
        dumpBitsMsb = true;
      } else if (value == "lsb") {
        dumpBitsMsb = false;
      } else {
        std::cerr << "--dump-bits accepts only lsb|msb\n";
        return 1;
      }
    } else if (argument.rfind("--dump-bits=", 0) == 0) {
      const std::string value = argument.substr(std::strlen("--dump-bits="));
      if (value == "msb") {
        dumpBitsMsb = true;
      } else if (value == "lsb") {
        dumpBitsMsb = false;
      } else {
        std::cerr << "--dump-bits accepts only lsb|msb\n";
        return 1;
      }
    } else if (argument == "-h" || argument == "--help") {
      std::cout << "Usage: astmeta dump <file> [--format=auto|bin|json] "
                   "[--profile=model|tree] [--out PATH] [--pretty|--compact] "
                   "[--verify] [--stats] [--dump-bits=lsb|msb]\n";
      return 0;
    } else if (argument.size() > 1 && argument[0] == '-') {
      std::cerr << "unknown option: " << argument << "\n";
      return 1;
    } else if (file.empty()) {
      file = argument;
    } else {
      std::cerr << "dump accepts only one input file\n";
      return 1;
    }
  }
  if (file.empty()) {
    std::cerr << "missing input file\n";
    return 1;
  }

  const astmeta::Result<astmeta::Schema> loaded = astmeta::Load(file, format);
  if (!loaded.ok()) {
    std::cerr << loaded.error().ToString() << "\n";
    return ExitCodeFor(loaded.error().code());
  }

  if (verify) {
    const astmeta::Result<void> validated = loaded->validate();
    if (!validated.ok()) {
      std::cerr << validated.error().ToString() << "\n";
      return 3;
    }
  }

  if (stats) {
    const auto bytes = astmeta::ToBytes(*loaded, "bin");
    std::cerr << "types " << loaded->types.size() << ", fields "
              << loaded->fields.size() << ", bin ";
    if (bytes.ok()) {
      std::cerr << bytes->size() << " B";
    } else {
      std::cerr << "?";
    }
    std::cerr << "\n";
  }

  astmeta::FormatOptions options;
  options.pretty = pretty;
  options.profile = profile;
  options.dump_bits_msb = dumpBitsMsb;
  const auto encoded = astmeta::ToBytes(*loaded, "json", options);
  if (!encoded.ok()) {
    std::cerr << encoded.error().ToString() << "\n";
    return ExitCodeFor(encoded.error().code());
  }

  if (!outPath.empty()) {
    std::ofstream output(outPath, std::ios::binary | std::ios::trunc);
    if (!output.is_open()) {
      std::cerr << "cannot write " << outPath << "\n";
      return 2;
    }
    output.write(reinterpret_cast<const char*>(encoded->data()),
                 static_cast<std::streamsize>(encoded->size()));
    output.put('\n');
    if (!output.good()) {
      std::cerr << "write failed: " << outPath << "\n";
      return 2;
    }
    std::cout << "wrote " << outPath << "\n";
    return 0;
  }

  std::cout.write(reinterpret_cast<const char*>(encoded->data()),
                  static_cast<std::streamsize>(encoded->size()));
  std::cout.put('\n');
  return 0;
}

// ---------------------------------------------------------------- convert

int RunConvert(int argc, char** argv) {
  std::string input;
  std::string output;
  std::string format = "auto";
  for (int i = 0; i < argc; ++i) {
    const std::string argument = argv[i];
    std::string value;
    if (argument == "--format") {
      if (!NextValue(argc, argv, &i, &value)) return 1;
      format = value;
    } else if (argument.rfind("--format=", 0) == 0) {
      format = argument.substr(std::strlen("--format="));
    } else if (argument == "-h" || argument == "--help") {
      std::cout << "Usage: astmeta convert <in> <out> [--format=...]\n";
      return 0;
    } else if (argument.size() > 1 && argument[0] == '-') {
      std::cerr << "unknown option: " << argument << "\n";
      return 1;
    } else if (input.empty()) {
      input = argument;
    } else if (output.empty()) {
      output = argument;
    } else {
      std::cerr << "convert accepts only an input and an output path\n";
      return 1;
    }
  }
  if (input.empty() || output.empty()) {
    std::cerr << "Usage: astmeta convert <in> <out> [--format=...]\n";
    return 1;
  }

  const auto loaded = astmeta::Load(input);
  if (!loaded.ok()) {
    std::cerr << loaded.error().ToString() << "\n";
    return ExitCodeFor(loaded.error().code());
  }

  const astmeta::Status saved = astmeta::Save(*loaded, output, format);
  if (!saved.ok()) {
    std::cerr << saved.error().ToString() << "\n";
    return ExitCodeFor(saved.error().code());
  }
  std::cout << "wrote " << output << "\n";
  return 0;
}

// ---------------------------------------------------------------- verify

int RunVerify(int argc, char** argv) {
  std::string file;
  bool probe = false;
  bool statics = false;
  for (int i = 0; i < argc; ++i) {
    const std::string argument = argv[i];
    if (argument == "--probe") {
      probe = true;
    } else if (argument == "--static") {
      statics = true;
    } else if (argument == "-h" || argument == "--help") {
      std::cout << "Usage: astmeta verify <file> [--static] [--probe]\n";
      return 0;
    } else if (argument.size() > 1 && argument[0] == '-') {
      std::cerr << "unknown option: " << argument << "\n";
      return 1;
    } else if (file.empty()) {
      file = argument;
    } else {
      std::cerr << "verify accepts only one file\n";
      return 1;
    }
  }
  if (file.empty()) {
    std::cerr << "missing input file\n";
    return 1;
  }

  if (probe) {
    std::ifstream input(file, std::ios::binary);
    if (!input.is_open()) {
      std::cerr << "cannot open " << file << "\n";
      return 2;
    }
    std::vector<std::uint8_t> head(512);
    input.read(reinterpret_cast<char*>(head.data()),
               static_cast<std::streamsize>(head.size()));
    const std::size_t read = static_cast<std::size_t>(input.gcount());
    head.resize(read);
    const astmeta::IDeserializer* reader =
        astmeta::FormatRegistry::Instance().Detect(head.data(), head.size());
    std::cout << (reader != nullptr ? reader->name() : "unknown") << "\n";
    return 0;
  }

  const auto loaded = astmeta::Load(file);
  if (!loaded.ok()) {
    std::cerr << loaded.error().ToString() << "\n";
    return ExitCodeFor(loaded.error().code());
  }

  // Load only checks the format; re-check type, layout and size consistency
  // explicitly here.
  (void)statics;
  const astmeta::Result<void> validated = loaded->validate();
  if (!validated.ok()) {
    std::cerr << validated.error().ToString() << "\n";
    return 3;
  }
  std::cout << "OK: " << loaded->types.size() << " types, "
            << loaded->fields.size() << " fields\n";
  return 0;
}

// ---------------------------------------------------------------- info

int RunInfo(int argc, char** argv) {
  for (int i = 0; i < argc; ++i) {
    const std::string argument = argv[i];
    if (argument == "-h" || argument == "--help") {
      std::cout << "Usage: astmeta info\n";
      return 0;
    }
    std::cerr << "info takes no arguments: " << argument << "\n";
    return 1;
  }

  const astmeta::FormatRegistry& registry = astmeta::FormatRegistry::Instance();
  std::cout << "astmeta " << ASTMETA_VERSION_STRING << "\n"
            << "payload byte order: "
            << (astmeta::kPayloadBigEndian ? "big" : "little") << "\n"
            << "default target: x86_64-pc-windows-msvc\n"
            << "supported targets: ";
  const std::vector<std::string> targets = astmeta::clang::SupportedTargets();
  for (std::size_t i = 0; i < targets.size(); ++i) {
    if (i != 0) std::cout << ", ";
    std::cout << targets[i];
  }
  std::cout << "\nwriters: ";
  const std::vector<std::string> writers = registry.WriterNames();
  for (std::size_t i = 0; i < writers.size(); ++i) {
    if (i != 0) std::cout << ", ";
    std::cout << writers[i];
  }
  std::cout << "\nreaders: ";
  const std::vector<std::string> readers = registry.ReaderNames();
  for (std::size_t i = 0; i < readers.size(); ++i) {
    if (i != 0) std::cout << ", ";
    std::cout << readers[i];
  }
  std::cout << "\n";
  return 0;
}

// ---------------------------------------------------------------- decode

bool ReadAllBytes(const std::string& path,
                  std::vector<std::uint8_t>* out) {
  std::ifstream input(path, std::ios::binary);
  if (!input.is_open()) return false;
  out->assign(std::istreambuf_iterator<char>(input),
              std::istreambuf_iterator<char>());
  return !input.bad();
}

std::vector<std::string> RecordTypeNames(const astmeta::Schema& schema) {
  std::vector<std::string> names;
  for (const astmeta::TypeDef& def : schema.types) {
    if (def.kind == astmeta::TypeKind::Struct ||
        def.kind == astmeta::TypeKind::Union) {
      names.push_back(def.name);
    }
  }
  return names;
}

int RunDecode(int argc, char** argv) {
  std::string metaPath;
  std::string payloadPath;
  std::string typeName;
  std::string outPath;
  bool pretty = true;
  bool charArraysAsStrings = false;
  bool listTypes = false;
  std::vector<std::string> stringPaths;

  for (int i = 0; i < argc; ++i) {
    const std::string argument = argv[i];
    std::string value;
    if (argument == "--type") {
      if (!NextValue(argc, argv, &i, &value)) return 1;
      typeName = value;
    } else if (argument.rfind("--type=", 0) == 0) {
      typeName = argument.substr(std::strlen("--type="));
    } else if (argument == "-o" || argument == "--out") {
      if (!NextValue(argc, argv, &i, &value)) return 1;
      outPath = value;
    } else if (argument == "--pretty") {
      pretty = true;
    } else if (argument == "--compact") {
      pretty = false;
    } else if (argument == "--strings") {
      charArraysAsStrings = true;
    } else if (argument == "--numbers") {
      charArraysAsStrings = false;
    } else if (argument == "--string") {
      if (!NextValue(argc, argv, &i, &value)) return 1;
      stringPaths.push_back(value);
    } else if (argument.rfind("--string=", 0) == 0) {
      stringPaths.push_back(argument.substr(std::strlen("--string=")));
    } else if (argument == "--list-types") {
      listTypes = true;
    } else if (argument == "-h" || argument == "--help") {
      std::cout << "Usage: astmeta decode <meta> <payload> [options]\n"
                << "\n"
                << "  --type NAME      struct/union type to decode; optional when the\n"
                << "                   schema has exactly one struct type\n"
                << "  -o, --out PATH   write JSON to PATH instead of stdout\n"
                << "  --pretty         indent output (default)\n"
                << "  --compact        single-line output\n"
                << "  --strings        emit all 1-D byte arrays as NUL-terminated strings\n"
                << "  --numbers        emit byte arrays as number arrays (default)\n"
                << "  --string PATH    emit the matching field as a string (repeatable);\n"
                << "                   a bare name matches any record, a dotted path\n"
                << "                   (e.g. class_teacher.person_name) matches exactly\n"
                << "  --list-types     print struct/union types in the schema and exit\n";
      return 0;
    } else if (argument.size() > 1 && argument[0] == '-') {
      std::cerr << "unknown option: " << argument << "\n";
      return 1;
    } else if (metaPath.empty()) {
      metaPath = argument;
    } else if (payloadPath.empty()) {
      payloadPath = argument;
    } else {
      std::cerr << "decode accepts exactly two input files\n";
      return 1;
    }
  }

  if (metaPath.empty()) {
    std::cerr << "missing metadata file\n";
    return 1;
  }
  const auto schema = astmeta::Load(metaPath);
  if (!schema.ok()) {
    std::cerr << schema.error().ToString() << "\n";
    return ExitCodeFor(schema.error().code());
  }

  const std::vector<std::string> recordTypes = RecordTypeNames(*schema);
  if (listTypes) {
    for (const std::string& name : recordTypes) std::cout << name << "\n";
    return 0;
  }

  if (typeName.empty()) {
    if (recordTypes.size() == 1) {
      typeName = recordTypes.front();
    } else if (recordTypes.empty()) {
      std::cerr << "schema has no struct/union type to decode\n";
      return 3;
    } else {
      std::cerr << "schema has multiple struct/union types; pass --type. Candidates:\n";
      for (const std::string& name : recordTypes) std::cerr << "  " << name << "\n";
      return 1;
    }
  }

  if (payloadPath.empty()) {
    std::cerr << "missing payload file\n";
    return 1;
  }
  std::vector<std::uint8_t> payloadBytes;
  if (!ReadAllBytes(payloadPath, &payloadBytes)) {
    std::cerr << "cannot open payload file: " << payloadPath << "\n";
    return 2;
  }

  astmeta::PayloadJsonOptions options;
  options.pretty = pretty;
  options.char_arrays_as_strings = charArraysAsStrings;
  options.string_paths = stringPaths;
  const astmeta::ByteRange payload{
      reinterpret_cast<const std::byte*>(payloadBytes.data()),
      payloadBytes.size()};
  const astmeta::Result<std::string> json =
      astmeta::PayloadToJson(*schema, payload, typeName, options);
  if (!json.ok()) {
    std::cerr << json.error().ToString() << "\n";
    return ExitCodeFor(json.error().code());
  }

  if (!outPath.empty()) {
    std::ofstream output(outPath, std::ios::binary | std::ios::trunc);
    if (!output.is_open()) {
      std::cerr << "cannot write " << outPath << "\n";
      return 2;
    }
    output.write(json->data(), static_cast<std::streamsize>(json->size()));
    output.put('\n');
    if (!output.good()) {
      std::cerr << "write failed: " << outPath << "\n";
      return 2;
    }
    std::cout << "wrote " << outPath << "\n";
    return 0;
  }

  std::cout.write(json->data(), static_cast<std::streamsize>(json->size()));
  std::cout.put('\n');
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    PrintUsage();
    return 1;
  }
  const std::string command = argv[1];
  if (command == "-h" || command == "--help" || command == "help") {
    PrintUsage();
    return 0;
  }
  if (command == "analyse" || command == "analyze") {
    return RunAnalyse(argc - 2, argv + 2);
  }
  if (command == "dump") return RunDump(argc - 2, argv + 2);
  if (command == "convert") return RunConvert(argc - 2, argv + 2);
  if (command == "verify") return RunVerify(argc - 2, argv + 2);
  if (command == "decode") return RunDecode(argc - 2, argv + 2);
  if (command == "info") return RunInfo(argc - 2, argv + 2);
  std::cerr << "unknown subcommand: " << command << "\n";
  PrintUsage();
  return 1;
}
