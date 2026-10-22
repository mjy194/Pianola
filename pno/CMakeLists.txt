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

# Decode throughput is a first-class goal: an unoptimised default build is
# ~2.9x slower than -O3 (59 ns/insn vs 20 ns/insn on the libc .text sample),
# which would make every later benchmark meaningless. Default to Release for
# single-config generators when the user did not choose a build type.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
    set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS
        Debug Release RelWithDebInfo MinSizeRel)
    message(STATUS "pianola: CMAKE_BUILD_TYPE not set, defaulting to Release")
endif()

include(GNUInstallDirs)

option(PNO_BUILD_TESTS "Build pianola tests" OFF)
option(PNO_BUILD_ICED_DIFF "Build iced differential decoder gate" OFF)
option(PNO_BUILD_BENCH "Build decoder performance benchmark" OFF)
set(PNO_DIFF_BINARY "/usr/lib/libc.so.6" CACHE FILEPATH "Binary used by iced differential gate")
set(PNO_DIFF_TEXT_START "0x243c0" CACHE STRING "Differential text file offset")
set(PNO_DIFF_TEXT_LENGTH "0x179cf9" CACHE STRING "Differential text byte length")
set(PNO_DIFF_TEXT_BASE "0x243c0" CACHE STRING "Differential guest address base")

option(PNO_ENABLE_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
if(PNO_ENABLE_SANITIZERS)
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
endif()

# The implementation targets will be added as the M0 sources land. Keeping
# this conditional makes the empty project configure cleanly from day one.
if(EXISTS "${PROJECT_SOURCE_DIR}/src/CMakeLists.txt")
    add_subdirectory(src)
else()
    message(STATUS "pianola: no src/CMakeLists.txt; configuring without targets")
endif()

if(PNO_BUILD_BENCH)
    add_executable(pianola_decode_bench
        ${PROJECT_SOURCE_DIR}/../research/decoder/pno_bench.c)
    target_link_libraries(pianola_decode_bench PRIVATE pianola::pianola)
    target_compile_definitions(pianola_decode_bench PRIVATE _POSIX_C_SOURCE=200809L)
endif()

if(PNO_BUILD_TESTS)
    enable_testing()
    if(EXISTS "${PROJECT_SOURCE_DIR}/tests/CMakeLists.txt")
        add_subdirectory(tests)
    else()
        message(STATUS "pianola: no tests/CMakeLists.txt; no tests configured")
    endif()
endif()
