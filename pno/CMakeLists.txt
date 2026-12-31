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
set(_pno_default_diff_binary "")
foreach(_pno_libc_cand IN ITEMS
    "/lib/x86_64-linux-gnu/libc.so.6"
    "/usr/lib/x86_64-linux-gnu/libc.so.6"
    "/usr/lib/libc.so.6"
    "/lib64/libc.so.6")
    if(EXISTS "${_pno_libc_cand}")
        set(_pno_default_diff_binary "${_pno_libc_cand}")
        break()
    endif()
endforeach()
set(PNO_DIFF_BINARY "${_pno_default_diff_binary}" CACHE FILEPATH "Binary used by iced differential gate")
set(PNO_DIFF_TEXT_START "" CACHE STRING "Optional differential text file offset (empty = parse ELF64 .text)")
set(PNO_DIFF_TEXT_LENGTH "" CACHE STRING "Optional differential text byte length (empty = parse ELF64 .text)")
set(PNO_DIFF_TEXT_BASE "" CACHE STRING "Optional differential guest address base (empty = parse ELF64 .text)")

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
