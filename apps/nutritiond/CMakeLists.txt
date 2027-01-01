cmake_minimum_required(VERSION 3.16)
project(nutritiond LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

file(GLOB NUTRITIOND_SRC src/*.cpp)
add_library(nutritiond_core ${NUTRITIOND_SRC})
target_include_directories(nutritiond_core PUBLIC include)

file(GLOB NUTRITIOND_TESTS tests/test_*.cpp)
add_executable(nutritiond_tests ${NUTRITIOND_TESTS})
target_include_directories(nutritiond_tests PRIVATE tests)
target_link_libraries(nutritiond_tests PRIVATE nutritiond_core)

enable_testing()
add_test(NAME nutritiond_tests COMMAND nutritiond_tests)
