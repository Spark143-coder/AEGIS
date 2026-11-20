cmake_minimum_required(VERSION 3.20)
project(compilers2_project LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# build type: debug defaulted
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Debug)
endif()


# release flags
set(CMAKE_CXX_FLAGS_RELEASE "-O3 -DNDEBUG")


# debug flags. uncomment either asan or tsan.
# asan
set(CMAKE_CXX_FLAGS_DEBUG "-g -O0 -Wall -Wextra -fno-omit-frame-pointer -fsanitize=address,undefined")
set(CMAKE_EXE_LINKER_FLAGS_DEBUG "-fsanitize=address,undefined")
# tsan
#set(CMAKE_CXX_FLAGS_DEBUG "-g -O0 -Wall -Wextra -fno-omit-frame-pointer -fsanitize=thread")
#set(CMAKE_EXE_LINKER_FLAGS_DEBUG "-fsanitize=thread")


# QUILL/SPDLOG
add_compile_definitions(
        SPDLOG_ACTIVE_LEVEL=$<IF:$<CONFIG:Debug>,SPDLOG_LEVEL_TRACE,SPDLOG_LEVEL_INFO>
)
add_compile_definitions(SPDLOG_HEADER_ONLY)


find_package(FLEX REQUIRED)
find_package(BISON REQUIRED)
find_package(spdlog REQUIRED)
find_package(fmt REQUIRED)


# BISON
bison_target(
        Parser
        ${CMAKE_CURRENT_SOURCE_DIR}/src/parser/parser.yy
        ${CMAKE_CURRENT_BINARY_DIR}/parser.tab.cpp
        COMPILE_FLAGS "-d"
)


# FLEX
flex_target(
        Lexer
        ${CMAKE_CURRENT_SOURCE_DIR}/src/lexer/lexer.l
        ${CMAKE_CURRENT_BINARY_DIR}/lexer.yy.cpp
)

add_flex_bison_dependency(Lexer Parser)


# main
add_executable(compiler_binary
        src/main.cpp
        src/ast/node.cpp
        src/codegen/codegen.cpp
        src/semantic/symbol_table.cpp
        src/semantic/semantic_analyzer.cpp
        ${BISON_Parser_OUTPUTS}
        ${FLEX_Lexer_OUTPUTS}
)
set_target_properties(compiler_binary PROPERTIES OUTPUT_NAME "aegis")   # rename
target_include_directories(compiler_binary PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
        ${CMAKE_CURRENT_BINARY_DIR}
)
target_link_libraries(compiler_binary PRIVATE spdlog::spdlog_header_only fmt::fmt-header-only)


# AEGIS runtime: print/read builtins for compiled AEGIS programs (runtime/aegis_rt.h).
# Link a program with:  clang prog.ll build/libaegis_rt.a -o prog
add_library(aegis_rt STATIC runtime/aegis_rt.c)
set_target_properties(aegis_rt PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
target_include_directories(aegis_rt PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/runtime)
target_compile_options(aegis_rt PRIVATE -Wall -Wextra)