cmake_minimum_required(VERSION 3.15)
project(BrainfuckCompiler VERSION 1.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
option(BFC_BUILD_TENLINE_COMPETITION "Build bf-compiler.exe for the ten-line code competition" ON)

file(GLOB SOURCES "src/*.cpp")

find_package(Python3 REQUIRED COMPONENTS Interpreter)
find_program(NASM_EXECUTABLE
        NAMES nasm nasm.exe
        HINTS
        "E:/ProgramFile/strawberry-perl/c/bin")

if(NOT NASM_EXECUTABLE)
    message(FATAL_ERROR "NASM is required to generate the PEB shellcode header. Set NASM_EXECUTABLE to your nasm.exe path.")
endif()

set(GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(PEB_SHELLCODE_ASM "${CMAKE_CURRENT_SOURCE_DIR}/src/utils/shellcode.asm")
set(PEB_SHELLCODE_BIN "${GENERATED_DIR}/shellcode_prologue.bin")
set(PEB_SHELLCODE_LST "${GENERATED_DIR}/shellcode_prologue.lst")
set(PEB_SHELLCODE_HEADER "${GENERATED_DIR}/shellcode_prologue.h")

add_custom_command(
        OUTPUT
        "${PEB_SHELLCODE_BIN}"
        "${PEB_SHELLCODE_LST}"
        "${PEB_SHELLCODE_HEADER}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${GENERATED_DIR}"
        COMMAND "${NASM_EXECUTABLE}" -f bin "${PEB_SHELLCODE_ASM}" -o "${PEB_SHELLCODE_BIN}" -l "${PEB_SHELLCODE_LST}"
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/src/utils/bin_to_header.py" "${PEB_SHELLCODE_BIN}" "${PEB_SHELLCODE_HEADER}" "kPebShellcodePrologue"
        DEPENDS
        "${PEB_SHELLCODE_ASM}"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/utils/bin_to_header.py"
        COMMENT "Assembling PEB shellcode and generating header"
        VERBATIM)

add_custom_target(generate_peb_shellcode DEPENDS
        "${PEB_SHELLCODE_BIN}"
        "${PEB_SHELLCODE_LST}"
        "${PEB_SHELLCODE_HEADER}")

set(BFC_TARGET_SOURCES
        ${SOURCES}
        src/frontend.h
        src/frontend.cpp
        src/main.cpp
        src/exceptions.h
        src/interpreter.h
        src/interpreter.cpp
        src/optimizer.h
        src/optimizer.cpp
        src/backend_pe.cpp
        src/backend_pe.h
        src/backend_peb.cpp
        src/backend_peb.h)

function(configure_bfc_target target_name)
    set(options TENLINE_COMPETITION)
    set(oneValueArgs OUTPUT_NAME)
    cmake_parse_arguments(BFC_TARGET "${options}" "${oneValueArgs}" "" ${ARGN})

    add_executable(${target_name} ${BFC_TARGET_SOURCES})
    add_dependencies(${target_name} generate_peb_shellcode)
    target_include_directories(${target_name} PRIVATE "${GENERATED_DIR}")

    if(BFC_TARGET_OUTPUT_NAME)
        set_target_properties(${target_name} PROPERTIES OUTPUT_NAME "${BFC_TARGET_OUTPUT_NAME}")
    endif()

    if(BFC_TARGET_TENLINE_COMPETITION)
        target_compile_definitions(${target_name} PRIVATE BFC_TENLINE_COMPETITION=1)
    endif()

    if(MSVC)
        target_compile_options(${target_name} PRIVATE /W4)
    else()
        target_compile_options(${target_name} PRIVATE -Wall -Wextra)
    endif()

    if(BFC_TARGET_TENLINE_COMPETITION)
        add_custom_command(TARGET ${target_name} POST_BUILD
                COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "$<TARGET_FILE:${target_name}>"
                "${CMAKE_CURRENT_SOURCE_DIR}/bf-compiler.exe"
                COMMENT "Copying competition compiler to project root")
    endif()
endfunction()

configure_bfc_target(bfc OUTPUT_NAME bfc)

if(BFC_BUILD_TENLINE_COMPETITION)
    configure_bfc_target(bf_competition OUTPUT_NAME "bf-compiler" TENLINE_COMPETITION)
endif()
