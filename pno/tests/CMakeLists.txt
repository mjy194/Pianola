add_executable(pianola_dec_test dec_test.c)
target_link_libraries(pianola_dec_test PRIVATE pianola::pianola)

set_source_files_properties(
    dec_test_framework.h
    dec_test_cases.h
    PROPERTIES HEADER_FILE_ONLY TRUE
)

add_test(NAME pianola.dec COMMAND pianola_dec_test)
