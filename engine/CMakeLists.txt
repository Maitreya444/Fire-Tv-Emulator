# The engine: pure C++17, no Android code, so it builds and tests on a PC.
cmake_minimum_required(VERSION 3.18)
project(khel_engine LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(KHEL_BUILD_TESTS "Build the engine tests" ON)
set(KHEL_SANITIZE "" CACHE STRING "Sanitizer for test builds: address, thread or empty")

add_library(khel_engine STATIC
    src/version.cpp
)
target_include_directories(khel_engine PUBLIC include)

if(MSVC)
    target_compile_options(khel_engine PRIVATE /W4 /permissive-)
else()
    target_compile_options(khel_engine PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wconversion)
endif()

if(KHEL_BUILD_TESTS AND NOT ANDROID)
    enable_testing()
    find_package(Threads REQUIRED)

    add_executable(engine_tests
        tests/main.cpp
        tests/ring_buffer_test.cpp
    )
    target_link_libraries(engine_tests PRIVATE khel_engine Threads::Threads)

    if(NOT MSVC)
        target_compile_options(engine_tests PRIVATE -Wall -Wextra)
        if(KHEL_SANITIZE)
            target_compile_options(engine_tests PRIVATE -fsanitize=${KHEL_SANITIZE} -fno-omit-frame-pointer -g)
            target_link_options(engine_tests PRIVATE -fsanitize=${KHEL_SANITIZE})
        endif()
    endif()

    add_test(NAME engine_tests COMMAND engine_tests)
endif()
