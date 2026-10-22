if(NOT DEFINED PNO_ICED_CHECK OR NOT DEFINED PNO_DIFF)
    message(FATAL_ERROR "PNO_ICED_CHECK and PNO_DIFF are required")
endif()

if(NOT DEFINED PNO_LIBC)
    set(PNO_LIBC "/usr/lib/libc.so.6")
endif()
if(NOT DEFINED PNO_TEXT_START)
    set(PNO_TEXT_START "0x243c0")
endif()
if(NOT DEFINED PNO_TEXT_LENGTH)
    set(PNO_TEXT_LENGTH "0x179cf9")
endif()
if(NOT DEFINED PNO_TEXT_BASE)
    set(PNO_TEXT_BASE "0x243c0")
endif()
if(NOT EXISTS "${PNO_LIBC}")
    message(FATAL_ERROR "missing differential input: ${PNO_LIBC}")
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
