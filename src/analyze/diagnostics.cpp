#include "astmeta/analyze/diagnostic.hpp"

#include <string>

namespace astmeta {

const char* SeverityName(Severity severity) {
  switch (severity) {
    case Severity::Note: return "note";
    case Severity::Warning: return "warning";
    case Severity::Error: return "error";
    case Severity::Fatal: return "fatal";
  }
  return "error";
}

std::string FormatDiagnostic(const Diagnostic& diagnostic) {
  std::string text;
  if (!diagnostic.loc.file.empty()) {
    text += diagnostic.loc.file;
    if (diagnostic.loc.line != 0) {
      text += ":" + std::to_string(diagnostic.loc.line);
      if (diagnostic.loc.column != 0) {
        text += ":" + std::to_string(diagnostic.loc.column);
      }
    }
    text += ": ";
  }
  text += SeverityName(diagnostic.severity);
  text += ": ";
  text += diagnostic.message;
  return text;
}

}  // namespace astmeta
