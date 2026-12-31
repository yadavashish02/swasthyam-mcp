#pragma once

#include <stdexcept>
#include <string>
#include <utility>

namespace swasthyam {

enum class ErrorCode {
    invalid_argument,
    not_found,
    conflict,
    unauthorized,
    forbidden,
    not_implemented,
};

class Error : public std::runtime_error {
public:
    Error(ErrorCode code, std::string message)
        : std::runtime_error(message), code_(code), message_(std::move(message)) {}

    ErrorCode code() const noexcept { return code_; }
    const std::string& message() const noexcept { return message_; }

private:
    ErrorCode code_;
    std::string message_;
};

template <typename T>
class Result {
public:
    static Result success(T value) {
        Result r;
        r.ok_ = true;
        r.value_ = std::move(value);
        return r;
    }

    static Result failure(Error error) {
        Result r;
        r.ok_ = false;
        r.error_ = std::move(error);
        return r;
    }

    static Result failure(ErrorCode code, std::string message) {
        return failure(Error{code, std::move(message)});
    }

    bool ok() const noexcept { return ok_; }
    explicit operator bool() const noexcept { return ok_; }

    const T& value() const {
        if (!ok_) {
            throw std::logic_error("Result::value() called on failure");
        }
        return value_;
    }
    T& value() {
        if (!ok_) {
            throw std::logic_error("Result::value() called on failure");
        }
        return value_;
    }

    const Error& error() const {
        if (ok_) {
            throw std::logic_error("Result::error() called on success");
        }
        return error_;
    }

private:
    bool ok_ = false;
    T value_{};
    Error error_{ErrorCode::not_implemented, "unset"};
};

template <>
class Result<void> {
public:
    static Result success() {
        Result r;
        r.ok_ = true;
        return r;
    }

    static Result failure(Error error) {
        Result r;
        r.ok_ = false;
        r.error_ = std::move(error);
        return r;
    }

    static Result failure(ErrorCode code, std::string message) {
        return failure(Error{code, std::move(message)});
    }

    bool ok() const noexcept { return ok_; }
    explicit operator bool() const noexcept { return ok_; }
    const Error& error() const {
        if (ok_) {
            throw std::logic_error("Result::error() called on success");
        }
        return error_;
    }

private:
    bool ok_ = false;
    Error error_{ErrorCode::not_implemented, "unset"};
};

}  // namespace swasthyam
