# Read the current test registrations and source locations on each CTest discovery.
function(discover_vm_tests suite source executable)
    file(READ "${source}" source_text)
    string(PREPEND source_text "\n")
    set(registration_pattern
        "\n[ \t]*TestCase[ \t]*\\{[ \t\r\n]*\"([A-Za-z_][A-Za-z_0-9]*)\"[ \t\r\n]*,[ \t\r\n]*([A-Za-z_][A-Za-z_0-9]*)[ \t\r\n]*\\}")
    string(REGEX MATCHALL "${registration_pattern}" registrations "${source_text}")

    foreach(registration IN LISTS registrations)
        string(REGEX MATCH "${registration_pattern}" registration_match "${registration}")
        set(test_case "${CMAKE_MATCH_1}")
        set(test_function "${CMAKE_MATCH_2}")
        set(test_name "${suite}.${test_case}")
        add_test("${test_name}" "${executable}" "${test_case}")

        # CMake Tools uses DEF_SOURCE_LINE to position the editor gutter action.
        string(REGEX MATCH "\n[ \t]*void[ \t]+${test_function}[ \t]*\\(" declaration "${source_text}")
        if(declaration)
            string(FIND "${source_text}" "${declaration}" declaration_offset)
            string(SUBSTRING "${source_text}" 0 ${declaration_offset} preceding_source)
            string(REGEX MATCHALL "\n" preceding_lines "${preceding_source}")
            list(LENGTH preceding_lines preceding_line_count)
            math(EXPR line_number "${preceding_line_count} + 1")
            set_tests_properties("${test_name}" PROPERTIES DEF_SOURCE_LINE "${source}:${line_number}")
        endif()
    endforeach()
endfunction()
