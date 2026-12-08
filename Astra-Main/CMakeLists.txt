cmake_minimum_required(VERSION 3.24)
project(AstraMain VERSION 1.0.0 LANGUAGES CXX)
if(NOT WIN32)
    message(FATAL_ERROR "Astra-Main is a Windows DX11 module.")
endif()
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Static CRT: the module is manually mapped, so it must not need the VC runtime DLL.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_library(AstraMain SHARED
    src/dllmain.cpp src/overlay.cpp src/log.cpp
    vendor/imgui/imgui.cpp vendor/imgui/imgui_draw.cpp
    vendor/imgui/imgui_tables.cpp vendor/imgui/imgui_widgets.cpp
    vendor/imgui/backends/imgui_impl_win32.cpp
    vendor/imgui/backends/imgui_impl_dx11.cpp)
target_include_directories(AstraMain PRIVATE src vendor/imgui vendor/imgui/backends)
target_compile_definitions(AstraMain PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(AstraMain PRIVATE /W4 /utf-8 /permissive- /EHsc)
target_link_libraries(AstraMain PRIVATE d3d11 dxgi psapi dinput8 dxguid)
set_target_properties(AstraMain PROPERTIES
    OUTPUT_NAME "Astra-Main"
    PREFIX ""
    SUFFIX ".dll"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/bin")

# Convenience for this workspace: drop the fresh module next to the loader too.
set(LOADER_BIN "${CMAKE_SOURCE_DIR}/../Astra-loader/bin/$<CONFIG>")
add_custom_command(TARGET AstraMain POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "${LOADER_BIN}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:AstraMain>" "${LOADER_BIN}/Astra-Main.dll"
    COMMENT "Copying Astra-Main.dll next to RageLoader.exe")