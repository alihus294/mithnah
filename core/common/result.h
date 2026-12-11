// Result<T>: the way our own code reports failure (docs/rebuild/CONVENTIONS.md section 3). We do not throw. A function that can fail
// returns Result<T> (a value or an Error) or Result<void> (success or an Error). Pure C++17, no Qt. Namespace mithnah::common.
#pragma once

#include <cstdlib>
#include <optional>
#include <string>
#include <utility>

namespace mithnah::common {

/// A failure. `code` is a stable, machine-readable identifier in "area.reason" form (for example "tzif.truncated"); tests compare it
/// and the operator-facing support code derives from it. `message` is developer English for the log; users never see it.
struct Error {
    std::string code;
    std::string message;
};

inline bool operator==(const Error& a, const Error& b) { return a.code == b.code && a.message == b.message; }
inline bool operator!=(const Error& a, const Error& b) { return !(a == b); }

namespace detail {
/// Reading the value of a failed Result (or the error of a successful one) is a programming error: stop at once, deterministically,
/// instead of undefined behaviour or an exception. Not reachable from correct code.
[[noreturn]] inline void resultMisuse() { std::abort(); }
}  // namespace detail

template <typename T>
class Result {
public:
    Result(T value) : value_(std::move(value)) {}  // NOLINT: implicit on purpose, `return x;` and `return Error{...};` both read well
    Result(Error error) : error_(std::move(error)) {}

    static Result success(T value) { return Result(std::move(value)); }
    static Result failure(std::string code, std::string message) { return Result(Error{std::move(code), std::move(message)}); }

    bool ok() const { return value_.has_value(); }
    explicit operator bool() const { return ok(); }

    const T& value() const& {
        if (!value_) detail::resultMisuse();
        return *value_;
    }
    T& value() & {
        if (!value_) detail::resultMisuse();
        return *value_;
    }
    T&& value() && {
        if (!value_) detail::resultMisuse();
        return std::move(*value_);
    }
    /// The value, or `fallback` on failure.
    T valueOr(T fallback) const& { return value_ ? *value_ : std::move(fallback); }

    const Error& error() const {
        if (value_) detail::resultMisuse();
        return error_;
    }

private:
    std::optional<T> value_;
    Error error_;
};

template <>
class Result<void> {
public:
    Result() = default;
    Result(Error error) : failed_(true), error_(std::move(error)) {}  // NOLINT: implicit on purpose

    static Result success() { return Result(); }
    static Result failure(std::string code, std::string message) { return Result(Error{std::move(code), std::move(message)}); }

    bool ok() const { return !failed_; }
    explicit operator bool() const { return ok(); }

    const Error& error() const {
        if (!failed_) detail::resultMisuse();
        return error_;
    }

private:
    bool failed_ = false;
    Error error_;
};

using Status = Result<void>;

}  // namespace mithnah::common
