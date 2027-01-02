cmake_minimum_required(VERSION 3.22)
project(UninstallBai LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)
include(CTest)

FetchContent_Declare(
    imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG        v1.93.1
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(imgui)

add_library(imgui_d3d11 STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_win32.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_dx11.cpp
)
target_include_directories(imgui_d3d11 PUBLIC
    ${imgui_SOURCE_DIR}
    ${imgui_SOURCE_DIR}/backends
)

add_executable(UninstallBai WIN32
    src/main.cpp
    src/win_utils.cpp
    src/settings.cpp
    src/registry_scanner.cpp
    src/leftover_scanner.cpp
    src/system_tools.cpp
    src/power_tools.cpp
    src/updater.cpp
    src/icon_cache.cpp
    src/size_scanner.cpp
    src/ui.cpp
    assets/uninstallbai.rc
)

target_link_libraries(UninstallBai PRIVATE
    imgui_d3d11
    d3d11
    dxgi
    dwmapi
    advapi32
    shell32
    ole32
    uuid
    shlwapi
    uxtheme
    winhttp
    bcrypt
    gdi32
    wintrust
    crypt32
)

target_compile_definitions(UninstallBai PRIVATE
    UNICODE
    _UNICODE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    IMGUI_DISABLE_OBSOLETE_FUNCTIONS
)

add_executable(UninstallBaiTests
    tests/logic_tests.cpp
)
add_test(NAME UninstallBaiLogicTests COMMAND UninstallBaiTests)

if(MSVC)
    target_compile_options(UninstallBai PRIVATE
        /W4 /permissive- /utf-8
        $<$<CONFIG:Release>:/O2 /GL /Gw /Gy /Zc:inline>
    )
    target_link_options(UninstallBai PRIVATE
        $<$<CONFIG:Release>:/LTCG /OPT:REF /OPT:ICF>
    )
    target_compile_options(UninstallBaiTests PRIVATE /W4 /permissive- /utf-8)
    set_property(TARGET UninstallBai PROPERTY
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
    )
    set_property(TARGET imgui_d3d11 PROPERTY
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
    )
    set_property(TARGET UninstallBaiTests PROPERTY
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
    )
endif()
