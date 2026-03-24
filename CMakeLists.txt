cmake_minimum_required(VERSION 3.15)
project(BrainfuckCompiler VERSION 1.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

file(GLOB SOURCES "src/*.cpp")

add_executable(bfc ${SOURCES}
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

if(MSVC)
    target_compile_options(bfc PRIVATE /W4)
else()
    target_compile_options(bfc PRIVATE -Wall -Wextra)
endif()