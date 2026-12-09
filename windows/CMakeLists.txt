cmake_minimum_required(VERSION 3.20)
project(ChooseBrowser LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_compile_options(/W4 /permissive- /utf-8)
add_compile_definitions(UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
add_compile_options("$<$<CONFIG:Release>:/O1;/GL;/Gy>")
add_link_options("$<$<CONFIG:Release>:/LTCG;/OPT:REF;/OPT:ICF>")

add_library(ChooseBrowserCore STATIC
    src/text.cpp
    src/url.cpp
    src/json.cpp
    src/chromium_profiles.cpp
    src/firefox_profiles.cpp
    src/browsers.cpp
    src/picker_model.cpp
    src/popup_model.cpp
    src/rules.cpp
    src/always_rules.cpp
    src/ipc.cpp
    src/settings.cpp
    src/registration.cpp
    src/source_app.cpp
    src/launch_kind.cpp
    src/link_history.cpp
    src/theme.cpp
    src/picker.cpp
)
target_include_directories(ChooseBrowserCore PUBLIC src)
target_link_libraries(ChooseBrowserCore PUBLIC
    user32 gdi32 msimg32 shell32 shlwapi comctl32 advapi32 ole32 oleaut32 uuid dwmapi uxtheme)

add_executable(ChooseBrowser WIN32
    src/main.cpp
    src/app.cpp
    src/tray.cpp
    src/settings_window.cpp
    src/title_prompt.cpp
    src/ctrl_click.cpp
    src/popup.cpp
    src/app.rc
    src/app.manifest
)
set_source_files_properties(src/app.rc PROPERTIES OBJECT_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/app.ico")
target_link_libraries(ChooseBrowser PRIVATE ChooseBrowserCore)
set_target_properties(ChooseBrowser PROPERTIES OUTPUT_NAME ChooseBrowser)

enable_testing()
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt")
    add_subdirectory(tests)
endif()
