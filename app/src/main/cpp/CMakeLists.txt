# Builds libkhel.so for Android: the engine plus the JNI bridge and,
# later, the OpenGL ES and Oboe code that only makes sense on Android.
cmake_minimum_required(VERSION 3.22.1)
project(khel_android LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# engine/ lives at the repository root, four levels up from here.
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../../../engine
                 ${CMAKE_CURRENT_BINARY_DIR}/engine)

add_library(khel SHARED
    jni_bridge.cpp
)

target_compile_options(khel PRIVATE -Wall -Wextra)
target_link_libraries(khel PRIVATE khel_engine log)
