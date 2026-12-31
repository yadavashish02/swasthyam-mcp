#pragma once

#include "swasthyam/error.hpp"

#include <cmath>
#include <exception>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

struct CheckFail {
    const char* file;
    int line;
    std::string message;
};

struct TestCase {
    const char* name;
    void (*fn)();
};

inline std::vector<TestCase>& test_registry() {
    static std::vector<TestCase> tests;
    return tests;
}

struct TestRegister {
    TestRegister(const char* name, void (*fn)()) { test_registry().push_back({name, fn}); }
};

#define TEST(name)                                                       \
    static void test_##name();                                           \
    static TestRegister register_##name(#name, test_##name);             \
    static void test_##name()

#define CHECK(cond)                                                                          \
    do {                                                                                     \
        if (!(cond)) {                                                                       \
            throw CheckFail{__FILE__, __LINE__, std::string("CHECK failed: ") + #cond};      \
        }                                                                                    \
    } while (0)

#define CHECK_EQ(a, b)                                                                       \
    do {                                                                                     \
        const auto& _a = (a);                                                                \
        const auto& _b = (b);                                                                \
        if (!(_a == _b)) {                                                                   \
            std::ostringstream _os;                                                          \
            _os << "CHECK_EQ failed: " << #a << " == " << #b;                                \
            throw CheckFail{__FILE__, __LINE__, _os.str()};                                  \
        }                                                                                    \
    } while (0)

#define CHECK_NEAR(a, b, eps)                                                                \
    do {                                                                                     \
        const double _a = static_cast<double>(a);                                            \
        const double _b = static_cast<double>(b);                                            \
        if (!(std::fabs(_a - _b) <= (eps))) {                                                \
            std::ostringstream _os;                                                          \
            _os << "CHECK_NEAR failed: " << #a << " ~= " << #b << " (" << _a << " vs " << _b \
                << ")";                                                                      \
            throw CheckFail{__FILE__, __LINE__, _os.str()};                                  \
        }                                                                                    \
    } while (0)

#define CHECK_THROWS(expr)                                                                   \
    do {                                                                                     \
        bool _threw = false;                                                                 \
        try {                                                                                \
            (void)(expr);                                                                    \
        } catch (const swasthyam::Error& _err) {                                             \
            if (_err.code() == swasthyam::ErrorCode::not_implemented) {                      \
                throw;                                                                       \
            }                                                                                \
            _threw = true;                                                                   \
        }                                                                                    \
        if (!_threw) {                                                                       \
            throw CheckFail{__FILE__, __LINE__, std::string("expected throw: ") + #expr};    \
        }                                                                                    \
    } while (0)

#define CHECK_ERROR(expr, expected_code)                                                     \
    do {                                                                                     \
        bool _matched = false;                                                               \
        try {                                                                                \
            (void)(expr);                                                                    \
        } catch (const swasthyam::Error& _err) {                                             \
            _matched = _err.code() == (expected_code);                                       \
            if (!_matched) {                                                                 \
                throw CheckFail{__FILE__, __LINE__,                                          \
                                std::string("wrong error code for ") + #expr};               \
            }                                                                                \
        }                                                                                    \
        if (!_matched) {                                                                     \
            throw CheckFail{__FILE__, __LINE__, std::string("expected error: ") + #expr};    \
        }                                                                                    \
    } while (0)

#define REQUIRE_OK(result)                                                                   \
    do {                                                                                     \
        auto&& _result = (result);                                                           \
        if (!_result.ok()) {                                                                 \
            throw CheckFail{__FILE__, __LINE__,                                              \
                            std::string("expected ok: ") + #result + " (" +                  \
                                _result.error().message() + ")"};                            \
        }                                                                                    \
    } while (0)

#define REQUIRE_ERR(result, expected_code)                                                   \
    do {                                                                                     \
        auto&& _result = (result);                                                           \
        if (_result.ok() || _result.error().code() != (expected_code)) {                     \
            throw CheckFail{__FILE__, __LINE__,                                              \
                            std::string("expected error ") + #expected_code + " from " +     \
                                #result};                                                    \
        }                                                                                    \
    } while (0)
