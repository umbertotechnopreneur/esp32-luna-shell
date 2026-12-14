function(cody_configure_pico_compat)
    idf_component_get_property(pico_target jmattsson__picotts COMPONENT_LIB)
    idf_component_get_property(pico_dir jmattsson__picotts COMPONENT_DIR)
    get_target_property(pico_sources ${pico_target} SOURCES)

    # Match the source SHA-256 records in jmattsson/picotts 1.1.4's CHECKSUMS.json.
    set(picoos_hash "1312f2194c6d62d0b19486e99e13d9d30253c9e6f7acece75e86c1036c7a0512")
    set(picopal_hash "da721a9b8f2570d6578fa74465aca5413eb740822b54dfb75f889747d910d519")
    set(compat_dir "${CMAKE_CURRENT_BINARY_DIR}/generated/pico-compat")
    file(MAKE_DIRECTORY "${compat_dir}")
    foreach(source_name IN ITEMS picoos picopal)
        set(original "${pico_dir}/pico/lib/${source_name}.c")
        set(generated "${compat_dir}/${source_name}.c")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${original}")
        file(SHA256 "${original}" actual_hash)
        if(NOT actual_hash STREQUAL "${${source_name}_hash}")
            message(FATAL_ERROR "PicoTTS ${source_name}.c differs from the pinned 1.1.4 source. Review the GCC compatibility changes.")
        endif()

        # GCC diagnoses casts in va_start and a potentially unwritten read byte.
        # The compat sources are only used in this build tree.
        file(READ "${original}" content)
        string(REPLACE "va_start(args, (char *)fmt);" "va_start(args, fmt);" content "${content}")
        if(source_name STREQUAL "picoos")
            string(REPLACE "va_start(args, (char *)f);" "va_start(args, f);" content "${content}")
            string(REPLACE [=[static picoos_bool picoos_StrRead (picoos_File f, picoos_char str[])
{
    picoos_uint32 i = 0;
    picoos_bool done = TRUE;
    picoos_char b;]=] [=[static picoos_bool picoos_StrRead (picoos_File f, picoos_char str[])
{
    picoos_uint32 i = 0;
    picoos_bool done = TRUE;
    picoos_char b = NULLC;]=] content "${content}")
        endif()

        set(previous_content "")
        if(EXISTS "${generated}")
            file(READ "${generated}" previous_content)
        endif()
        if(NOT content STREQUAL previous_content)
            file(WRITE "${generated}" "${content}")
        endif()

        # Keep the vendor's source flags and the picoos Xtensa workaround.
        get_source_file_property(source_flags "${original}" DIRECTORY "${pico_dir}" COMPILE_FLAGS)
        get_source_file_property(source_options "${original}" DIRECTORY "${pico_dir}" COMPILE_OPTIONS)
        if(source_flags STREQUAL "NOTFOUND" OR
           (source_name STREQUAL "picoos" AND NOT "-Dpicoos_quick_exp=picoos_quick_nope" IN_LIST source_options))
            message(FATAL_ERROR "PicoTTS ${source_name}.c is missing its pinned source compile settings.")
        endif()
        set_source_files_properties("${generated}" DIRECTORY "${pico_dir}" PROPERTIES COMPILE_FLAGS "${source_flags}")
        if(NOT source_options STREQUAL "NOTFOUND")
            set_source_files_properties("${generated}" DIRECTORY "${pico_dir}" PROPERTIES COMPILE_OPTIONS "${source_options}")
        endif()

        list(FIND pico_sources "${original}" source_index)
        if(source_index EQUAL -1)
            message(FATAL_ERROR "PicoTTS target does not contain the pinned ${source_name}.c source.")
        endif()
        list(REMOVE_AT pico_sources ${source_index})
        list(INSERT pico_sources ${source_index} "${generated}")
    endforeach()
    set_property(TARGET ${pico_target} PROPERTY SOURCES "${pico_sources}")
endfunction()
