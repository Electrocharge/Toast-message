cmake_minimum_required(VERSION 3.22)
project(ToastMessage LANGUAGES CXX ASM)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(ToastMessage SHARED src/main.cpp src/detour.S)
target_compile_options(ToastMessage PRIVATE -fvisibility=hidden -fvisibility-inlines-hidden)
target_link_options(ToastMessage PRIVATE
    -static-libstdc++
     -Wl,-soname,libToastMessage.so"
    -Wl,-z,max-page-size=16384)
find_library(log-lib log REQUIRED)
target_link_libraries(ToastMessage PRIVATE ${log-lib})
