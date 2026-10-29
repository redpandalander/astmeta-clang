#ifndef ASTMETA_ANALYZE_DIAGNOSTIC_HPP
#define ASTMETA_ANALYZE_DIAGNOSTIC_HPP

#include <cstdint>
#include <string>

#include "astmeta/model.hpp"

namespace astmeta {

// Diagnostic severity: warn maps to Warning, error maps to Error/Fatal.
enum class Severity : std::uint8_t { Note = 0, Warning, Error, Fatal };

// One diagnostic: severity + message + location. The specific reason goes in message; no clause numbers.
struct Diagnostic {
  Severity severity = Severity::Error;
  std::string message;
  SourceLoc loc;

  bool IsError() const {
    return severity == Severity::Error || severity == Severity::Fatal;
  }
};

const char* SeverityName(Severity severity);

// Formatted as "D:/x.h:12:3: error: message"; the "file:line:column" prefix is omitted when there is no location.
std::string FormatDiagnostic(const Diagnostic& diagnostic);

}  // namespace astmeta

#endif /* ASTMETA_ANALYZE_DIAGNOSTIC_HPP */
