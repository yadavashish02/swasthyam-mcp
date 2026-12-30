CXX ?= c++
CXXFLAGS ?= -std=c++20 -Wall -Wextra -Werror -O0 -g
INCLUDES := -Iinclude -Itests

SRC := src/stubs.cpp
TEST_SRC := $(wildcard tests/test_*.cpp)
TEST_BIN := build/nutritiond_tests

.PHONY: test clean

test: $(TEST_BIN)
	./$(TEST_BIN)

$(TEST_BIN): $(SRC) $(TEST_SRC) $(wildcard include/swasthyam/*.hpp) tests/harness.hpp tests/support.hpp
	mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) $(SRC) $(TEST_SRC) -o $(TEST_BIN)

clean:
	rm -rf build
