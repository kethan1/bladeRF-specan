# Generates a library whose header declares the contents of files as byte arrays,
# named like the files with every special character replaced by an underscore.
function(embed_files target)
    set(declarations "")
    set(definitions "")
    foreach(path IN LISTS ARGN)
        get_filename_component(file_name ${path} NAME)
        string(MAKE_C_IDENTIFIER ${file_name} name)
        file(READ ${path} bytes HEX)
        string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${bytes}")
        string(APPEND declarations "extern const std::span<const unsigned char> ${name};\n")
        string(APPEND definitions
            "static const unsigned char ${name}_bytes[] = {${bytes}};\n"
            "const std::span<const unsigned char> ${name}(${name}_bytes);\n"
        )
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${path})
    endforeach()

    set(directory ${CMAKE_CURRENT_BINARY_DIR}/${target})
    file(CONFIGURE OUTPUT ${directory}/${target}.hpp CONTENT
        "#pragma once\n\n#include <span>\n\nnamespace ${target} {\n@declarations@}\n" @ONLY)
    file(CONFIGURE OUTPUT ${directory}/${target}.cpp CONTENT
        "#include \"${target}.hpp\"\n\nnamespace ${target} {\n@definitions@}\n" @ONLY)
    add_library(${target} STATIC ${directory}/${target}.cpp)
    target_include_directories(${target} PUBLIC ${directory})
endfunction()
