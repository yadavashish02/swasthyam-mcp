CXX ?= c++
CXXFLAGS ?= -std=c++20 -Wall -Wextra -Werror -O0 -g
INCLUDES := -Iinclude -Itests -Isrc

PQXX_CFLAGS := $(shell pkg-config --cflags libpqxx 2>/dev/null)
PQXX_LIBDIR := $(shell pkg-config --variable=libdir libpqxx 2>/dev/null)
# Packaged libpqxx before 7.10.7 exports pqxx::type_name and double-frees under
# GCC 15 when linked dynamically. Prefer the static archive when it is present.
ifneq ($(wildcard $(PQXX_LIBDIR)/libpqxx.a),)
PQXX_LIBS := $(PQXX_LIBDIR)/libpqxx.a -lpq
else
PQXX_LIBS := $(shell pkg-config --libs libpqxx 2>/dev/null)
ifeq ($(PQXX_LIBS),)
PQXX_LIBS := -lpqxx -lpq
else
PQXX_LIBS += -lpq
endif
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
