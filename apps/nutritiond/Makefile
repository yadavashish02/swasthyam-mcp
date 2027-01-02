CXX ?= c++
CXXFLAGS ?= -std=c++20 -Wall -Wextra -Werror -O0 -g
INCLUDES := -Iinclude -Itests -Isrc

PQXX_CFLAGS := $(shell pkg-config --cflags libpqxx 2>/dev/null)
PQXX_LIBS := $(shell pkg-config --libs libpqxx 2>/dev/null)
ifeq ($(PQXX_LIBS),)
PQXX_LIBS := -lpqxx -lpq
else
PQXX_LIBS += -lpq
endif

SRC := $(wildcard src/*.cpp)
TEST_SRC := $(wildcard tests/test_*.cpp)
TEST_BIN := build/nutritiond_tests

.PHONY: test clean

test: $(TEST_BIN)
	./$(TEST_BIN)

$(TEST_BIN): $(SRC) $(TEST_SRC) $(wildcard include/swasthyam/*.hpp) src/internal.hpp src/pg.hpp tests/harness.hpp tests/support.hpp
	mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) $(PQXX_CFLAGS) $(SRC) $(TEST_SRC) -o $(TEST_BIN) $(PQXX_LIBS)

clean:
	rm -rf build
