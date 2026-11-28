cmake_minimum_required(VERSION 3.24)
project(Widget VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Keep binaries clean and modular
add_library(widget_core STATIC
    src/core/countdown_math.cpp
    src/core/json_store.cpp
    src/core/memory_trim.cpp
    src/core/startup.cpp
    src/core/poster_search.cpp
    src/core/sys_telemetry.cpp
    src/core/updater.cpp
)

target_include_directories(widget_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_definitions(widget_core PUBLIC UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)

if(MSVC)
    target_compile_options(widget_core PRIVATE /W4 /WX /permissive- /EHsc /utf-8 /Zc:__cplusplus)
    set_target_properties(widget_core PROPERTIES
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
    )
endif()

target_link_libraries(widget_core PUBLIC
    winhttp
    advapi32
    shell32
    ole32
    setupapi
)

add_executable(Widget WIN32
    src/main.cpp
    src/render/clock_renderer.cpp
    src/render/d2d_context.cpp
    src/render/coupon_renderer.cpp
    src/render/settings_renderer.cpp
    src/windows/tray_icon.cpp
    src/windows/widget_window.cpp
    src/windows/settings_window.cpp
    src/app.rc
)

target_link_libraries(Widget PRIVATE
    widget_core
    d2d1
    dwrite
    windowscodecs
    dwmapi
    comdlg32
    gdi32
    user32
    uxtheme
    shlwapi
)

if(MSVC)
    target_compile_options(Widget PRIVATE /W4 /WX /permissive- /EHsc /utf-8 /Zc:__cplusplus)
    set_target_properties(Widget PROPERTIES
        WIN32_EXECUTABLE TRUE
        OUTPUT_NAME "Widget"
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
    )
endif()

enable_testing()
add_executable(widget_tests
    tests/core_tests.cpp
)
target_link_libraries(widget_tests PRIVATE widget_core)
if(MSVC)
    target_compile_options(widget_tests PRIVATE /W4 /WX /permissive- /EHsc /utf-8 /Zc:__cplusplus)
    set_target_properties(widget_tests PROPERTIES
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
    )
endif()

add_test(NAME core_unit_tests COMMAND widget_tests)
