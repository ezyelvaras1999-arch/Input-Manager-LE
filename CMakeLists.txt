cmake_minimum_required(VERSION 3.20)
project(InputManagerLE LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Core + tests build everywhere (Linux CI runs them). The plugins are Windows x86 only.
add_library(imcore STATIC core/ImCore.cpp)
target_include_directories(imcore PUBLIC core)

enable_testing()
add_executable(core_tests tests/core_tests.cpp)
target_link_libraries(core_tests PRIVATE imcore)
add_test(NAME core_tests COMMAND core_tests)

if(WIN32)
    if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
        message(FATAL_ERROR "Skyrim Legendary Edition is 32-bit: configure with  -A Win32  (MSVC)  or an i686 toolchain.")
    endif()
    if(MSVC)
        set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")  # static CRT, nothing to install
        add_compile_options(/W3 /utf-8)
    else()
        add_link_options(-static -static-libgcc -static-libstdc++)
    endif()

    add_library(InputManager SHARED src/ImMain.cpp src/Win32Hooks.cpp src/CursorFix.cpp)
    target_link_libraries(InputManager PRIVATE imcore)
    set_target_properties(InputManager PROPERTIES PREFIX "")

    add_library(MouseMode SHARED src/MouseModeMain.cpp src/Win32Hooks.cpp)
    target_include_directories(MouseMode PRIVATE core)
    set_target_properties(MouseMode PROPERTIES PREFIX "")

    foreach(t InputManager MouseMode)
        target_link_libraries(${t} PRIVATE user32 kernel32)
    endforeach()

    # Data/SKSE/Plugins layout, ready to zip
    install(TARGETS InputManager MouseMode RUNTIME DESTINATION Data/SKSE/Plugins LIBRARY DESTINATION Data/SKSE/Plugins)
endif()
