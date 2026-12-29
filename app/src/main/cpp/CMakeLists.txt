# Builds libkhel.so for Android: the engine plus the JNI bridge, the OpenGL ES
# renderer and Oboe audio, which only make sense on Android.
cmake_minimum_required(VERSION 3.22.1)
project(khel_android LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Log messages say in which file they are. Not where on this PC: the app may go to other people.
get_filename_component(KHEL_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../../../.. ABSOLUTE)
add_compile_options("-fmacro-prefix-map=${KHEL_ROOT}/=")

# engine/ lives at the repository root, four levels up from here.
set(KHEL_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(KHEL_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../../../engine
                 ${CMAKE_CURRENT_BINARY_DIR}/engine)

# Oboe comes from the com.google.oboe:oboe Gradle package (prefab).
find_package(oboe REQUIRED CONFIG)

add_library(khel SHARED
    android_log.cpp
    frame_timing.cpp
    gl_renderer.cpp
    jni_bridge.cpp
    oboe_audio.cpp
    session.cpp
    shared_texture.cpp
)

target_compile_options(khel PRIVATE -Wall -Wextra)
target_link_libraries(khel PRIVATE khel_engine oboe::oboe EGL GLESv2 log android)
