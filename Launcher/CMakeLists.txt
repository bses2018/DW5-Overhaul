cmake_minimum_required(VERSION 3.24)
project(DW5Launcher VERSION 0.1.0 LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")  # static CRT: no redist needed

# Keep the build machine's folders out of the binary.
file(TO_NATIVE_PATH "${CMAKE_BINARY_DIR}/" _bin)
file(TO_NATIVE_PATH "${CMAKE_SOURCE_DIR}/" _src)
add_compile_options("/d1trimfile:${_bin}" "/d1trimfile:${_src}" /utf-8)

# To reuse a checkout: -DFETCHCONTENT_SOURCE_DIR_IMGUI=<folder>
include(FetchContent)
FetchContent_Declare(imgui GIT_REPOSITORY https://github.com/ocornut/imgui.git GIT_TAG v1.93.1 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(imgui)
add_library(imgui STATIC ${imgui_SOURCE_DIR}/imgui.cpp ${imgui_SOURCE_DIR}/imgui_draw.cpp ${imgui_SOURCE_DIR}/imgui_tables.cpp
  ${imgui_SOURCE_DIR}/imgui_widgets.cpp ${imgui_SOURCE_DIR}/backends/imgui_impl_dx11.cpp ${imgui_SOURCE_DIR}/backends/imgui_impl_win32.cpp)
target_include_directories(imgui PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
target_compile_definitions(imgui PUBLIC IMGUI_DISABLE_OBSOLETE_FUNCTIONS IMGUI_DISABLE_DEMO_WINDOWS)

set(PARTS src/app.cpp src/start.cpp src/shim.cpp src/theme.cpp src/tool.cpp src/json.cpp src/settings.cpp src/page_play.cpp
  src/page_install.cpp src/page_settings.cpp src/page_mods.cpp src/page_saves.cpp src/page_hd.cpp src/page_empires.cpp)
add_executable(DW5Launcher WIN32 src/main.cpp ${PARTS} src/launcher.rc src/launcher.manifest)
target_compile_definitions(DW5Launcher PRIVATE _CRT_SECURE_NO_WARNINGS UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN LAUNCHER_VERSION="beta 1")
target_compile_options(DW5Launcher PRIVATE /W4)
target_link_libraries(DW5Launcher PRIVATE imgui d3d11 d3dcompiler dxgi dwmapi shell32 ole32 windowscodecs shlwapi bcrypt)

# Checks without a window: launcher_test.exe <empty folder>
add_executable(stand_in_game WIN32 tests/stand_in_game.cpp)  # takes the place of the game, shows nothing
add_executable(launcher_test tests/launcher_test.cpp ${PARTS})
add_dependencies(launcher_test stand_in_game)
target_include_directories(launcher_test PRIVATE src)
target_compile_definitions(launcher_test PRIVATE _CRT_SECURE_NO_WARNINGS UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN LAUNCHER_VERSION="test")
target_compile_options(launcher_test PRIVATE /W4)
target_link_libraries(launcher_test PRIVATE imgui d3d11 d3dcompiler dxgi dwmapi shell32 ole32 windowscodecs shlwapi bcrypt)
