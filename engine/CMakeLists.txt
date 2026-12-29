# The engine: pure C++17, no Android code, so it builds and tests on a PC.
cmake_minimum_required(VERSION 3.18)
project(khel_engine LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(KHEL_BUILD_TESTS "Build the engine tests" ON)
option(KHEL_BUILD_TOOLS "Build the desktop runner" ON)
set(KHEL_SANITIZE "" CACHE STRING "Sanitizer for every target: address, thread or empty")

if(KHEL_SANITIZE AND NOT MSVC)
    add_compile_options(-fsanitize=${KHEL_SANITIZE} -fno-omit-frame-pointer -g)
    add_link_options(-fsanitize=${KHEL_SANITIZE})
endif()

find_package(ZLIB REQUIRED)
find_package(Threads REQUIRED)

set(KHEL_LIBRETRO_INCLUDE ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/libretro)

# Connects two homes. Its own tests stay out, and its server is only for ours.
set(NO_TESTS ON)
if(ANDROID)
    set(NO_SERVER ON)
endif()
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../third_party/libjuice ${CMAKE_CURRENT_BINARY_DIR}/libjuice EXCLUDE_FROM_ALL)

add_library(khel_engine STATIC
    src/bmp.cpp
    src/console.cpp
    src/core.cpp
    src/dynamic_library.cpp
    src/emulator.cpp
    src/frame_pacer.cpp
    src/game_scanner.cpp
    src/ice_link.cpp
    src/log.cpp
    src/online_play.cpp
    src/resampler.cpp
    src/rom.cpp
    src/save_store.cpp
    src/save_worker.cpp
    src/udp_link.cpp
    src/version.cpp
    src/viewport.cpp
    src/zip_reader.cpp
)
target_include_directories(khel_engine PUBLIC include ${KHEL_LIBRETRO_INCLUDE})
target_link_libraries(khel_engine PRIVATE LibJuice::LibJuiceStatic)
target_link_libraries(khel_engine PUBLIC ZLIB::ZLIB Threads::Threads ${CMAKE_DL_LIBS})

if(MSVC)
    target_compile_options(khel_engine PRIVATE /W4 /permissive-)
else()
    target_compile_options(khel_engine PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wconversion)
endif()

if(NOT ANDROID)
    if(KHEL_BUILD_TESTS)
        enable_testing()

        # A stand-in libretro core with known behaviour, used by the tests.
        add_library(fake_core MODULE tests/fake_core.cpp)
        target_include_directories(fake_core PRIVATE ${KHEL_LIBRETRO_INCLUDE} include)
        set_target_properties(fake_core PROPERTIES PREFIX "")

        add_executable(engine_tests
            tests/main.cpp
            tests/ring_buffer_test.cpp
            tests/rom_test.cpp
            tests/timing_test.cpp
            tests/save_test.cpp
            tests/core_test.cpp
            tests/emulator_test.cpp
            tests/online_test.cpp
            tests/scanner_test.cpp
        )
        target_link_libraries(engine_tests PRIVATE khel_engine LibJuice::LibJuiceStatic)
        target_compile_definitions(engine_tests PRIVATE
            KHEL_FAKE_CORE="$<TARGET_FILE:fake_core>"
            KHEL_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
        add_dependencies(engine_tests fake_core)
        add_test(NAME engine_tests COMMAND engine_tests)
    endif()

    if(KHEL_BUILD_TOOLS)
        add_executable(desktop_runner ../tools/desktop-runner/main.cpp)
        target_link_libraries(desktop_runner PRIVATE khel_engine)
    endif()
endif()
