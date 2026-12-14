cmake_minimum_required(VERSION 3.22)
project(ToastMessage LANGUAGES CXX ASM)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(TOAST_MODMENU_INCLUDE "" CACHE PATH "preloader-android include/ for the Testing module")

add_library(ToastMessage SHARED src/main.cpp src/detour.S)
target_compile_options(ToastMessage PRIVATE -fvisibility=hidden -fvisibility-inlines-hidden)
if(TOAST_MODMENU_INCLUDE)
    target_compile_definitions(ToastMessage PRIVATE TOAST_HAS_MODMENU=1)
    target_include_directories(ToastMessage PRIVATE ${TOAST_MODMENU_INCLUDE})
    set_property(TARGET ToastMessage PROPERTY ANDROID_STL c++_shared)
    target_link_options(ToastMessage PRIVATE
        -Wl,-soname,libToastMessage.so
        -Wl,-z,max-page-size=16384)
else()
    target_link_options(ToastMessage PRIVATE
        -static-libstdc++
        -Wl,-soname,libToastMessage.so
        -Wl,-z,max-page-size=16384)
endif()
find_library(log-lib log REQUIRED)
target_link_libraries(ToastMessage PRIVATE ${log-lib})
