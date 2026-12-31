add_executable(pianola_dec_test dec_test.c)
target_link_libraries(pianola_dec_test PRIVATE pianola::pianola)

set_source_files_properties(
    dec_test_framework.h
    dec_test_cases.h
    PROPERTIES HEADER_FILE_ONLY TRUE
)

add_test(NAME pianola.dec COMMAND pianola_dec_test)

add_executable(pianola_lft_test lft_test.c)
target_link_libraries(pianola_lft_test PRIVATE pianola::pianola)
add_test(NAME pianola.lft COMMAND pianola_lft_test)

if(PNO_BUILD_ICED_DIFF)
    set(PNO_ICED_CHECK "${PROJECT_SOURCE_DIR}/../research/decoder/iced-check/target/release/iced_check"
        CACHE FILEPATH "Path to iced_check")
    if(NOT EXISTS "${PNO_ICED_CHECK}")
        message(FATAL_ERROR "PNO_BUILD_ICED_DIFF requires iced_check at ${PNO_ICED_CHECK}")
    endif()

    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    add_executable(pianola_dec_diff
        ${PROJECT_SOURCE_DIR}/../research/decoder/diff/diff.c)
    target_link_libraries(pianola_dec_diff PRIVATE pianola::pianola)
    add_test(NAME pianola.dec.iced
        COMMAND ${CMAKE_COMMAND}
            -DPNO_ICED_CHECK=${PNO_ICED_CHECK}
            -DPNO_DIFF=$<TARGET_FILE:pianola_dec_diff>
            -DPNO_LIBC=${PNO_DIFF_BINARY}
            -DPNO_TEXT_START=${PNO_DIFF_TEXT_START}
            -DPNO_TEXT_LENGTH=${PNO_DIFF_TEXT_LENGTH}
            -DPNO_TEXT_BASE=${PNO_DIFF_TEXT_BASE}
            -DPNO_PYTHON=${Python3_EXECUTABLE}
            -DPNO_CORPUS_SCRIPT=${CMAKE_CURRENT_SOURCE_DIR}/run_iced_corpus.py
            -P ${CMAKE_CURRENT_SOURCE_DIR}/run_iced_diff.cmake)

    add_test(NAME pianola.dec.iced.scalar
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/run_iced_scalar.py
            ${PNO_ICED_CHECK} $<TARGET_FILE:pianola_dec_diff>
            ${CMAKE_CURRENT_BINARY_DIR}/scalar-matrix)
    set(_pno_default_extra_binaries "/usr/bin/bash;/usr/bin/ls;/usr/bin/python3")
    foreach(_pno_libm_cand IN ITEMS
        "/lib/x86_64-linux-gnu/libm.so.6"
        "/usr/lib/x86_64-linux-gnu/libm.so.6"
        "/usr/lib/libm.so.6"
        "/lib64/libm.so.6")
        if(EXISTS "${_pno_libm_cand}")
            list(APPEND _pno_default_extra_binaries "${_pno_libm_cand}")
            break()
        endif()
    endforeach()
    set(PNO_DIFF_EXTRA_BINARIES "${_pno_default_extra_binaries}"
        CACHE STRING "Additional ELF64 inputs; VEX/EVEX unsupported forms are allowed")
    foreach(binary IN LISTS PNO_DIFF_EXTRA_BINARIES)
        if(EXISTS "${binary}")
            get_filename_component(name "${binary}" NAME)
            add_test(NAME pianola.dec.iced.${name}
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/run_iced_corpus.py
                    --forbid-legacy-unsupported
                    ${PNO_ICED_CHECK} $<TARGET_FILE:pianola_dec_diff> "${binary}")
        endif()
    endforeach()
endif()

if(UNIX)
    add_executable(pianola_vec_transaction_test vec_transaction_test.c)
    target_link_libraries(pianola_vec_transaction_test PRIVATE pianola::pianola)
    add_test(NAME pianola.dec.vec_transaction COMMAND pianola_vec_transaction_test)
endif()
