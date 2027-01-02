cmake_minimum_required(VERSION 3.16)
project(nutritiond LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(PkgConfig REQUIRED)
pkg_check_modules(PQXX REQUIRED libpqxx)
find_file(PQXX_STATIC_LIB libpqxx.a
          PATHS ${PQXX_LIBRARY_DIRS} /usr/lib /usr/lib/x86_64-linux-gnu /usr/local/lib
          NO_DEFAULT_PATH)
if(NOT PQXX_STATIC_LIB)
    find_file(PQXX_STATIC_LIB libpqxx.a)
endif()

file(GLOB NUTRITIOND_SRC src/*.cpp)
add_library(nutritiond_core ${NUTRITIOND_SRC})
target_include_directories(nutritiond_core PUBLIC include PRIVATE src ${PQXX_INCLUDE_DIRS})
if(PQXX_STATIC_LIB)
    # Avoid the GCC 15 + packaged libpqxx type_name double-free on dynamic link.
    target_link_libraries(nutritiond_core PUBLIC ${PQXX_STATIC_LIB} pq)
else()
    target_link_libraries(nutritiond_core PUBLIC ${PQXX_LIBRARIES} pq)
endif()
target_compile_options(nutritiond_core PRIVATE ${PQXX_CFLAGS_OTHER})

file(GLOB NUTRITIOND_TESTS tests/test_*.cpp)
add_executable(nutritiond_tests ${NUTRITIOND_TESTS})
target_include_directories(nutritiond_tests PRIVATE tests)
target_link_libraries(nutritiond_tests PRIVATE nutritiond_core)

enable_testing()
add_test(NAME nutritiond_tests COMMAND nutritiond_tests)
