add_executable(pianola_dec_test dec_test.c)
target_link_libraries(pianola_dec_test PRIVATE pianola::pianola)

add_test(NAME pianola.dec COMMAND pianola_dec_test)
