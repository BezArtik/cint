#src/CMakeLists.txt

add_library(interpreter-lib STATIC)

target_link_libraries(interpreter-lib PUBLIC ast-headers)
target_compile_features(interpreter-lib PUBLIC cxx_std_23)

add_dependencies(interpreter-lib generate_ast)

target_sources(interpreter-lib PRIVATE
    lexer/lexer.cpp
    parser/parser.cpp
    core/error/diagnostic_renderer.cpp
    core/builtins/builtins.cpp
    core/memory/arena.cpp
    core/value/value.cpp
    bytecode/compiler.cpp
    runtime/vm.cpp
    debug/tokens_dump.cpp
    debug/ast_dump.cpp
    debug/bytecode_dump.cpp
)

target_include_directories(interpreter-lib PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../include>
)


add_executable(cint main.cpp)
target_link_libraries(cint PRIVATE interpreter-lib CLI11::CLI11)
add_dependencies(cint generate_ast)


if(ENABLE_SANITIZERS)
    set(SAN_FLAGS -fsanitize=address,undefined -fno-omit-frame-pointer)

    target_compile_options(interpreter-lib PRIVATE ${SAN_FLAGS})
    target_link_options(interpreter-lib PRIVATE ${SAN_FLAGS})

    target_compile_options(cint PRIVATE ${SAN_FLAGS})
    target_link_options(cint PRIVATE ${SAN_FLAGS})
endif()


if(ENABLE_WARNINGS_AS_ERRORS)
    set(WARN_FLAGS -Wall -Wextra -Wpedantic -Werror)

    target_compile_options(interpreter-lib PRIVATE ${WARN_FLAGS})
    target_compile_options(cint PRIVATE ${WARN_FLAGS})
endif()
