#include "harness.hpp"

#include <iostream>

int main() {
    int failed = 0;
    int passed = 0;
    for (const auto& test : test_registry()) {
        try {
            test.fn();
            ++passed;
            std::cout << "PASS  " << test.name << "\n";
        } catch (const CheckFail& fail) {
            ++failed;
            std::cout << "FAIL  " << test.name << "  " << fail.file << ":" << fail.line << "  "
                      << fail.message << "\n";
        } catch (const std::exception& ex) {
            ++failed;
            std::cout << "FAIL  " << test.name << "  exception: " << ex.what() << "\n";
        } catch (...) {
            ++failed;
            std::cout << "FAIL  " << test.name << "  unknown exception\n";
        }
    }
    std::cout << "\n" << passed << " passed, " << failed << " failed, "
              << (passed + failed) << " total\n";
    return failed == 0 ? 0 : 1;
}
