# tests/CMakeLists.txt

add_executable(tests
    harness/assertions.cpp
    harness/pipeline.cpp
    harness/spec.cpp
    suite/runner.cpp
)

target_link_libraries(tests PRIVATE
    interpreter-lib
    GTest::gtest_main
)

target_include_directories(tests PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

set(CINT_SUITE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/suite")
target_compile_definitions(tests PRIVATE
    CINT_SUITE_DIR="${CINT_SUITE_DIR}"
)

if(ENABLE_SANITIZERS)
    set(SAN_FLAGS -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_compile_options(tests PRIVATE ${SAN_FLAGS})
    target_link_options(tests PRIVATE ${SAN_FLAGS})
endif()

if(ENABLE_WARNINGS_AS_ERRORS)
    set(WARN_FLAGS -Wall -Wextra -Wpedantic -Werror)
    target_compile_options(tests PRIVATE ${WARN_FLAGS})
endif()

include(GoogleTest)
gtest_discover_tests(tests
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
)
