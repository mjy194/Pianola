add_library(pianola STATIC
    dec.c
    dec_general.c
    dec_vec.c
    dec_vec_ext.c
    dec_tables.c
    dec_x87_mem.c
    lft.c
    dec_internal.h
    dec_vec_shared.h
    dec_read.h
    dec_prefix.h
    dec_prefix_collect.def
    dec_mem.h
    dec_addr32_64.def
    dec_sib.def
    dec_forms.def
    dec_opcodes.def
    vec_keyid.def
    vec_tab.def
    vec_forms.def
    vec_emitters.def
    vec_emit_tab.def
    vec_groups.def
)
set_source_files_properties(
    dec_internal.h
    dec_vec_shared.h
    dec_read.h
    dec_prefix.h
    dec_prefix_collect.def
    dec_mem.h
    dec_addr32_64.def
    dec_sib.def
    dec_forms.def
    dec_opcodes.def
    vec_keyid.def
    vec_tab.def
    vec_forms.def
    vec_emitters.def
    vec_emit_tab.def
    vec_groups.def
    PROPERTIES HEADER_FILE_ONLY TRUE
)

add_library(pianola::pianola ALIAS pianola)

target_include_directories(pianola
    PUBLIC
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/inc>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

target_compile_features(pianola PUBLIC c_std_11)
target_compile_options(pianola PRIVATE -fno-stack-protector -fomit-frame-pointer)
