add_library(pianola STATIC
    dec.c
    dec_tables.c
    dec_internal.h
    dec_forms.def
    dec_opcodes.def
)
set_source_files_properties(
    dec_internal.h
    dec_forms.def
    dec_opcodes.def
    PROPERTIES HEADER_FILE_ONLY TRUE
)

add_library(pianola::pianola ALIAS pianola)

target_include_directories(pianola
    PUBLIC
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/inc>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

target_compile_features(pianola PUBLIC c_std_11)
