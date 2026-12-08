cmake_minimum_required(VERSION 3.24)
project(RageLoader VERSION 1.0.0 LANGUAGES CXX RC)
if(NOT WIN32)
    message(FATAL_ERROR "RageLoader uses Win32 and DirectX 11. Build on Windows.")
endif()
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
add_library(imgui STATIC
    vendor/imgui/imgui.cpp vendor/imgui/imgui_draw.cpp
    vendor/imgui/imgui_tables.cpp vendor/imgui/imgui_widgets.cpp
    vendor/imgui/backends/imgui_impl_win32.cpp
    vendor/imgui/backends/imgui_impl_dx11.cpp)
target_include_directories(imgui PUBLIC vendor/imgui vendor/imgui/backends)
target_compile_definitions(imgui PUBLIC UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)

# kdmapper maps the driver blob from expand-ragemp-v2 into the kernel.
add_library(kdmapper STATIC
    vendor/kdmapper/intel_driver.cpp vendor/kdmapper/kdmapper.cpp
    vendor/kdmapper/portable_executable.cpp vendor/kdmapper/service.cpp
    vendor/kdmapper/utils.cpp)
target_include_directories(kdmapper PUBLIC vendor/kdmapper/include)
target_compile_definitions(kdmapper PRIVATE UNICODE _UNICODE)
target_compile_options(kdmapper PRIVATE /W4 /utf-8 /permissive- /EHsc)
target_link_libraries(kdmapper PUBLIC ntdll psapi advapi32)

# DLL injection through the driver: comm channel, ExtendMap and entry hijack,
# ported from C:\Project\expand-ragemp-v2\cheat-loader\mapper.
add_library(expand STATIC
    vendor/expand/mapper/modmap/comm.cpp
    vendor/expand/mapper/modmap/map.cpp
    vendor/expand/mapper/modmap/hijack.cpp
    vendor/expand/mapper/bytes/dec_base.cpp)
target_include_directories(expand PUBLIC
    vendor/expand vendor/expand/mapper/modmap vendor/expand/mapper/bytes src)
# The ported code is ANSI-based (LoadLibraryA, PROCESSENTRY32), exactly as it
# was built in expand-ragemp-v2, so it must not see UNICODE/_UNICODE.
target_compile_options(expand PRIVATE /W3 /utf-8 /EHsc)
target_link_libraries(expand PUBLIC psapi)

add_executable(RageLoader WIN32
    src/main.cpp src/app.cpp src/snow.cpp src/snow_model.cpp
    src/ui.cpp src/preferences.cpp src/log.cpp src/inject.cpp
    src/loader.cpp assets/app.rc)
target_include_directories(RageLoader PRIVATE src assets)
target_link_libraries(RageLoader PRIVATE imgui kdmapper expand d3d11 dxgi d3dcompiler dwmapi
    windowscodecs ole32 shell32)
target_compile_options(RageLoader PRIVATE /W4 /utf-8 /permissive- /EHsc)
target_link_options(RageLoader PRIVATE /MANIFEST:NO)
set_target_properties(RageLoader PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/bin"
    VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}/bin/$<CONFIG>")
include(CTest)
if(BUILD_TESTING)
    add_executable(snow_tests tests/snow_tests.cpp src/snow_model.cpp)
    target_include_directories(snow_tests PRIVATE src)
    target_compile_options(snow_tests PRIVATE /W4 /utf-8 /EHsc)
    add_test(NAME snow_physics COMMAND snow_tests)

    add_executable(log_tests tests/log_tests.cpp src/log.cpp)
    target_include_directories(log_tests PRIVATE src vendor/kdmapper/include)
    target_compile_options(log_tests PRIVATE /W4 /utf-8 /EHsc)
    target_link_libraries(log_tests PRIVATE shell32 ole32)
    add_test(NAME session_log COMMAND log_tests)
endif()