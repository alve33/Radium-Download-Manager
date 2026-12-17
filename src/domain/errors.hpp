// SPDX-License-Identifier: Apache-2.0
// Radium Domain Layer — Typed Error Categories & Result<T>
// Pure C++20: zero Win32, SQLite, or UI dependencies.
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace radium {

enum class ErrorCategory {
    kNone = 0,
    kNetwork,
    kFilesystem,
    kDatabase,
    kInvalidRequest,
    kConfiguration,
    kSecurity,
    kInternal,
    kCancelled,
    kConflict
};

inline std::string_view ErrorCategoryToString(ErrorCategory cat) noexcept {
    switch (cat) {
        case ErrorCategory::kNetwork: return "NETWORK";
        case ErrorCategory::kFilesystem: return "FILESYSTEM";
        case ErrorCategory::kDatabase: return "DATABASE";
        case ErrorCategory::kInvalidRequest: return "INVALID_REQUEST";
        case ErrorCategory::kConfiguration: return "CONFIGURATION";
        case ErrorCategory::kSecurity: return "SECURITY";
        case ErrorCategory::kInternal: return "INTERNAL";
        case ErrorCategory::kCancelled: return "CANCELLED";
        case ErrorCategory::kConflict: return "CONFLICT";
        case ErrorCategory::kNone:
        default: return "NONE";
    }
}

inline ErrorCategory ClassifyErrorCode(std::string_view code) noexcept {
    if (code.empty()) return ErrorCategory::kNone;
    if (code.rfind("ERR_NET", 0) == 0 || code.rfind("ERR_HTTP", 0) == 0 ||
        code.rfind("ERR_FTP", 0) == 0 || code.rfind("ERR_TIMEOUT", 0) == 0 ||
        code.rfind("ERR_CONNECTION", 0) == 0 || code.rfind("ERR_TORRENT_NO_PEERS", 0) == 0) {
        return ErrorCategory::kNetwork;
    }
    if (code == "ERR_FILE_EXISTS" || code == "ERR_DUPLICATE_TASK" || code == "ERR_CONFLICT") {
        return ErrorCategory::kConflict;
    }
    if (code.rfind("ERR_FILE", 0) == 0 || code.rfind("ERR_DISK", 0) == 0 ||
        code.rfind("ERR_IO", 0) == 0 || code.rfind("ERR_PATH", 0) == 0 ||
        code.rfind("ERR_TORRENT_STORAGE", 0) == 0) {
        return ErrorCategory::kFilesystem;
    }
    if (code.rfind("ERR_DB", 0) == 0 || code.rfind("ERR_SQLITE", 0) == 0) {
        return ErrorCategory::kDatabase;
    }
    if (code.rfind("ERR_SEC", 0) == 0 || code.rfind("ERR_AV", 0) == 0 ||
        code.rfind("ERR_SSRF", 0) == 0 || code.rfind("ERR_AUTH", 0) == 0) {
        return ErrorCategory::kSecurity;
    }
    if (code.rfind("ERR_CANCEL", 0) == 0 || code == "ERR_ABORTED") {
        return ErrorCategory::kCancelled;
    }
    if (code.rfind("ERR_CONFIG", 0) == 0 || code.rfind("ERR_SETTINGS", 0) == 0) {
        return ErrorCategory::kConfiguration;
    }
    if (code.rfind("ERR_INVALID", 0) == 0 || code.rfind("ERR_UNSUPPORTED", 0) == 0 ||
        code.rfind("ERR_NOT_FOUND", 0) == 0) {
        return ErrorCategory::kInvalidRequest;
    }
    return ErrorCategory::kInternal;
}

struct Error {
    std::string code;
    std::string message;
    bool retryable{false};
    bool user_action_resumable{false};
    ErrorCategory category{ErrorCategory::kNone};
    std::string context;

    Error() = default;
    Error(std::string code_val,
          std::string msg_val,
          bool retryable_val = false,
          bool resumable_val = false,
          ErrorCategory cat_val = ErrorCategory::kNone,
          std::string ctx_val = {})
        : code(std::move(code_val)),
          message(std::move(msg_val)),
          retryable(retryable_val),
          user_action_resumable(resumable_val),
          category(cat_val == ErrorCategory::kNone ? ClassifyErrorCode(code) : cat_val),
          context(std::move(ctx_val)) {}

    Error WithContext(std::string extra) const {
        Error copy = *this;
        if (copy.context.empty()) {
            copy.context = std::move(extra);
        } else {
            copy.context += " -> " + extra;
        }
        return copy;
    }
};

template <typename T>
struct Result {
    std::optional<T> value;
    std::optional<Error> error;

    bool ok() const { return !error.has_value(); }
    static Result<T> Ok(T val) { return Result<T>{std::move(val), std::nullopt}; }
    static Result<T> Err(std::string code, std::string msg, bool retryable = false, bool resumable = false) {
        return Result<T>{std::nullopt, Error{std::move(code), std::move(msg), retryable, resumable}};
    }
    static Result<T> Err(ErrorCategory cat, std::string code, std::string msg, bool retryable = false, bool resumable = false) {
        return Result<T>{std::nullopt, Error{std::move(code), std::move(msg), retryable, resumable, cat}};
    }
    static Result<T> FromError(Error err) {
        return Result<T>{std::nullopt, std::move(err)};
    }
};

template <>
struct Result<void> {
    std::optional<Error> error;

    bool ok() const { return !error.has_value(); }
    static Result<void> Ok() { return Result<void>{std::nullopt}; }
    static Result<void> Err(std::string code, std::string msg, bool retryable = false, bool resumable = false) {
        return Result<void>{Error{std::move(code), std::move(msg), retryable, resumable}};
    }
    static Result<void> Err(ErrorCategory cat, std::string code, std::string msg, bool retryable = false, bool resumable = false) {
        return Result<void>{Error{std::move(code), std::move(msg), retryable, resumable, cat}};
    }
    static Result<void> FromError(Error err) {
        return Result<void>{std::move(err)};
    }
};

} // namespace radium
