if(NOT DEFINED PNO_ICED_CHECK OR NOT DEFINED PNO_DIFF)
    message(FATAL_ERROR "PNO_ICED_CHECK and PNO_DIFF are required")
endif()

if(NOT DEFINED PNO_LIBC OR PNO_LIBC STREQUAL "")
    foreach(_pno_libc_cand IN ITEMS
        "/lib/x86_64-linux-gnu/libc.so.6"
        "/usr/lib/x86_64-linux-gnu/libc.so.6"
        "/usr/lib/libc.so.6"
        "/lib64/libc.so.6")
        if(EXISTS "${_pno_libc_cand}")
            set(PNO_LIBC "${_pno_libc_cand}")
            break()
        endif()
    endforeach()
endif()
if(NOT EXISTS "${PNO_LIBC}")
    message(FATAL_ERROR "missing differential input: ${PNO_LIBC}")
endif()

if(NOT DEFINED PNO_TEXT_START OR PNO_TEXT_START STREQUAL ""
   OR NOT DEFINED PNO_TEXT_LENGTH OR PNO_TEXT_LENGTH STREQUAL ""
   OR NOT DEFINED PNO_TEXT_BASE OR PNO_TEXT_BASE STREQUAL "")
    if(NOT DEFINED PNO_PYTHON OR PNO_PYTHON STREQUAL "")
        find_program(PNO_PYTHON NAMES python3 python REQUIRED)
    endif()
    if(NOT DEFINED PNO_CORPUS_SCRIPT OR PNO_CORPUS_SCRIPT STREQUAL "")
        set(PNO_CORPUS_SCRIPT "${CMAKE_CURRENT_LIST_DIR}/run_iced_corpus.py")
    endif()
    execute_process(
        COMMAND "${PNO_PYTHON}" "${PNO_CORPUS_SCRIPT}"
            --forbid-legacy-unsupported
            "${PNO_ICED_CHECK}" "${PNO_DIFF}" "${PNO_LIBC}"
        RESULT_VARIABLE corpus_rc
        OUTPUT_VARIABLE corpus_out
        ERROR_VARIABLE corpus_err)
    message(STATUS "pianola iced diff (${PNO_LIBC}): ${corpus_out}")
    if(NOT corpus_rc EQUAL 0)
        message(FATAL_ERROR "pianola iced diff failed (${corpus_rc}): ${corpus_err}")
    endif()
    return()
endif()

set(PNO_DUMP "${CMAKE_CURRENT_BINARY_DIR}/pianola-libc.text.iced")
execute_process(
    COMMAND "${PNO_ICED_CHECK}" dump_full "${PNO_TEXT_START}" "${PNO_TEXT_LENGTH}" "${PNO_LIBC}"
    OUTPUT_FILE "${PNO_DUMP}"
    RESULT_VARIABLE dump_rc
    ERROR_VARIABLE dump_err)
if(NOT dump_rc EQUAL 0)
    message(FATAL_ERROR "iced_check dump failed (${dump_rc}): ${dump_err}")
endif()

execute_process(
    COMMAND "${PNO_DIFF}" "${PNO_LIBC}" "${PNO_DUMP}" --base "${PNO_TEXT_BASE}" --strict
        --report "${CMAKE_CURRENT_BINARY_DIR}/pianola-libc.diff.txt"
    RESULT_VARIABLE diff_rc
    OUTPUT_VARIABLE diff_out
    ERROR_VARIABLE diff_err)
message(STATUS "pianola iced diff: ${diff_out}")
if(NOT diff_rc EQUAL 0)
    message(FATAL_ERROR "pianola iced diff failed (${diff_rc}): ${diff_err}")
endif()
