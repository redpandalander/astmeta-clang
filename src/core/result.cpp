#include "astmeta/result.hpp"

#include <string>

namespace astmeta {

const char* ErrorCodeName(ErrorCode code) {
  switch (code) {
    case ErrorCode::Ok: return "Ok";
    case ErrorCode::Usage: return "Usage";
    case ErrorCode::Io: return "Io";
    case ErrorCode::FormatMismatch: return "FormatMismatch";
    case ErrorCode::UnsupportedVersion: return "UnsupportedVersion";
    case ErrorCode::Corrupt: return "Corrupt";
    case ErrorCode::Truncated: return "Truncated";
    case ErrorCode::CrcMismatch: return "CrcMismatch";
    case ErrorCode::InvalidModel: return "InvalidModel";
    case ErrorCode::InvalidSchema: return "InvalidSchema";
    case ErrorCode::Internal: return "Internal";
  }
  return "Unknown";
}

std::string Error::ToString() const {
  std::string text;
  if (!location_.empty()) {
    text += location_;
    text += ": ";
  }
  text += message_;
  return text;
}

}  // namespace astmeta
