cmake_minimum_required(VERSION 3.20)

project(pianola
    VERSION 0.1.0
    DESCRIPTION "x86-64 same-ISA dynamic binary translation engine"
    LANGUAGES C
)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(GNUInstallDirs)

option(PNO_BUILD_TESTS "Build pianola tests" OFF)

# The implementation targets will be added as the M0 sources land. Keeping
# this conditional makes the empty project configure cleanly from day one.
if(EXISTS "${PROJECT_SOURCE_DIR}/src/CMakeLists.txt")
    add_subdirectory(src)
else()
    message(STATUS "pianola: no src/CMakeLists.txt; configuring without targets")
endif()

if(PNO_BUILD_TESTS)
    enable_testing()
    if(EXISTS "${PROJECT_SOURCE_DIR}/tests/CMakeLists.txt")
        add_subdirectory(tests)
    else()
        message(STATUS "pianola: no tests/CMakeLists.txt; no tests configured")
    endif()
endif()
