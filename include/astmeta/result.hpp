#ifndef ASTMETA_RESULT_HPP
#define ASTMETA_RESULT_HPP

#include <cstdint>
#include <optional>
#include <string>
#include <utility>

#include "astmeta/source_loc.hpp"

namespace astmeta {

// Error code set. Every failure is expressed as "error code + message".
enum class ErrorCode : std::uint8_t {
  Ok = 0,
  Usage,
  Io,
  FormatMismatch,
  UnsupportedVersion,
  Corrupt,
  Truncated,
  CrcMismatch,
  InvalidModel,
  InvalidSchema,
  Internal,
};

const char* ErrorCodeName(ErrorCode code);

// One failure: error code + message + optional location ("file:offset" while loading, "file:line:column" while analyzing).
class Error {
 public:
  Error() = default;
  Error(ErrorCode code, std::string message)
      : code_(code), message_(std::move(message)) {}

  ErrorCode code() const { return code_; }
  const std::string& message() const { return message_; }
  const std::string& location() const { return location_; }
  const SourceLoc& source_loc() const { return sourceLoc_; }

  void SetLocation(std::string location) { location_ = std::move(location); }
  void SetSourceLoc(SourceLoc loc) {
    sourceLoc_ = std::move(loc);
    if (location_.empty() && !sourceLoc_.file.empty()) {
      location_ = sourceLoc_.file + ":" + std::to_string(sourceLoc_.line) + ":" +
                  std::to_string(sourceLoc_.column);
    }
  }

  // Formatted as "D:/x.h:12:3: message"; the prefix is omitted when there is no location.
  std::string ToString() const;

 private:
  ErrorCode code_ = ErrorCode::Ok;
  std::string message_;
  std::string location_;
  SourceLoc sourceLoc_;
};

inline Error MakeError(ErrorCode code, std::string message) {
  return Error(code, std::move(message));
}

// Success with a value or failure. T must be movable; results do not throw.
template <typename T>
class Result {
 public:
  Result(T value) : value_(std::move(value)) {}  // NOLINT(runtime/explicit)
  Result(Error error) : error_(std::move(error)) {}  // NOLINT(runtime/explicit)

  bool ok() const { return value_.has_value(); }
  explicit operator bool() const { return ok(); }

  const T& operator*() const { return *value_; }
  T& operator*() { return *value_; }
  const T* operator->() const { return &*value_; }
  T* operator->() { return &*value_; }

  const Error& error() const { return error_; }

 private:
  std::optional<T> value_;
  Error error_;
};

// void specialization: expresses success or failure only.
template <>
class Result<void> {
 public:
  Result() = default;
  Result(Error error) : ok_(false), error_(std::move(error)) {}  // NOLINT

  bool ok() const { return ok_; }
  explicit operator bool() const { return ok_; }
  const Error& error() const { return error_; }

 private:
  bool ok_ = true;
  Error error_;
};

using Status = Result<void>;

}  // namespace astmeta

#endif /* ASTMETA_RESULT_HPP */
