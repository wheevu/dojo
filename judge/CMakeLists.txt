cmake_minimum_required(VERSION 3.16)

# Works two ways:
#   cmake -S judge -B judge/build   (standalone)
#   add_subdirectory(judge)         (inside the reviewer-app build)
# Nothing here reads parent variables, and every variable set here stays in this
# directory scope, so the parent build is unaffected.
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(dojo_judge LANGUAGES CXX)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(judge
    src/diff.cpp
    src/diff.h
    src/main.cpp
    src/runner.cpp
    src/runner.h
)

target_compile_options(judge PRIVATE -Wall -Wextra)

# --selftest needs the shipped fixtures; both build layouts point at this source dir.
target_compile_definitions(judge PRIVATE
    JUDGE_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/problems"
)
