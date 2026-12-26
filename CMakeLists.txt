cmake_minimum_required(VERSION 3.20)
project(InputManagerLE LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Static CRT for every target (plugins have nothing to install). Must be set BEFORE the targets are created.
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    add_compile_options(/W3 /utf-8)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
endif()
if(WIN32)
    add_compile_definitions(NOMINMAX)
endif()

# Core + tests build everywhere (Linux CI runs them). The plugins are Windows x86 only.
add_library(imcore STATIC core/ImCore.cpp core/VkCore.cpp)
target_include_directories(imcore PUBLIC core)

enable_testing()
add_executable(core_tests tests/core_tests.cpp)
target_link_libraries(core_tests PRIVATE imcore)
add_test(NAME core_tests COMMAND core_tests)

if(WIN32)
    if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
        message(FATAL_ERROR "Skyrim Legendary Edition is 32-bit: configure with  -A Win32  (MSVC)  or an i686 toolchain.")
    endif()
    if(NOT MSVC)
        add_link_options(-static -static-libgcc -static-libstdc++)
    endif()

    set(IMGUI_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui)
    add_library(InputManager SHARED src/ImMain.cpp src/Win32Hooks.cpp src/CursorFix.cpp src/InputGate.cpp src/KhaosPage.cpp src/HudView.cpp src/D3DHud.cpp src/MenuWatch.cpp src/Inject.cpp src/VKeyboard.cpp src/VkView.cpp src/PapyrusEvents.cpp
        ${IMGUI_DIR}/imgui.cpp ${IMGUI_DIR}/imgui_draw.cpp ${IMGUI_DIR}/imgui_tables.cpp ${IMGUI_DIR}/imgui_widgets.cpp
        ${IMGUI_DIR}/backends/imgui_impl_dx9.cpp ${IMGUI_DIR}/backends/imgui_impl_win32.cpp)
    target_include_directories(InputManager PRIVATE ${IMGUI_DIR})
    target_link_libraries(InputManager PRIVATE imcore gdi32 imm32 dwmapi)
    set_target_properties(InputManager PROPERTIES PREFIX "")

    add_library(MouseMode SHARED src/MouseModeMain.cpp src/Win32Hooks.cpp)
    target_include_directories(MouseMode PRIVATE core)
    set_target_properties(MouseMode PROPERTIES PREFIX "")

    foreach(t InputManager MouseMode)
        target_link_libraries(${t} PRIVATE user32 kernel32)
    endforeach()

    # Mod layout (what Mod Organizer / a manual install expects inside the mod folder): SKSE/Plugins/*.dll
    install(TARGETS InputManager MouseMode RUNTIME DESTINATION SKSE/Plugins LIBRARY DESTINATION SKSE/Plugins)
endif()
