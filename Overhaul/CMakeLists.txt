cmake_minimum_required(VERSION 3.24)
project(DW5Overhaul LANGUAGES C CXX)

# The game is a 32-bit process: everything here must be built for Win32.
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "Configure with a 32-bit toolchain, e.g. cmake --preset x86-release")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")  # static CRT: no redist needed

# Keep the build machine's folders out of the binary (__FILE__ in SDL's asserts).
if(MSVC)
  file(TO_NATIVE_PATH "${CMAKE_BINARY_DIR}/" _bin)
  file(TO_NATIVE_PATH "${CMAKE_SOURCE_DIR}/" _src)
  add_compile_options("/d1trimfile:${_bin}" "/d1trimfile:${_src}")
endif()

# To reuse an SDL checkout: -DFETCHCONTENT_SOURCE_DIR_SDL3=<folder>
include(FetchContent)
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SDL_RENDER OFF CACHE BOOL "" FORCE)
set(SDL_GPU OFF CACHE BOOL "" FORCE)
set(SDL_CAMERA OFF CACHE BOOL "" FORCE)
set(SDL_AUDIO OFF CACHE BOOL "" FORCE)
set(SDL_VIDEO ON CACHE BOOL "" FORCE)  # the gamepad subsystem needs video's event plumbing
FetchContent_Declare(SDL3
  GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
  GIT_TAG release-3.4.22
  GIT_SHALLOW TRUE)
FetchContent_Declare(minhook
  GIT_REPOSITORY https://github.com/TsudaKageyu/minhook.git
  GIT_TAG v1.3.4
  GIT_SHALLOW TRUE)
FetchContent_Declare(imgui
  GIT_REPOSITORY https://github.com/ocornut/imgui.git
  GIT_TAG v1.93.1
  GIT_SHALLOW TRUE)
if(MSVC AND FETCHCONTENT_SOURCE_DIR_SDL3)  # a checkout elsewhere: its folder stays out as well
  file(TO_NATIVE_PATH "${FETCHCONTENT_SOURCE_DIR_SDL3}/" _sdl)
  add_compile_options("/d1trimfile:${_sdl}")
endif()
FetchContent_MakeAvailable(minhook SDL3 imgui)

# Dear ImGui has no CMake build of its own.
add_library(imgui STATIC
  ${imgui_SOURCE_DIR}/imgui.cpp
  ${imgui_SOURCE_DIR}/imgui_draw.cpp
  ${imgui_SOURCE_DIR}/imgui_tables.cpp
  ${imgui_SOURCE_DIR}/imgui_widgets.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_dx9.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_win32.cpp)
target_include_directories(imgui PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
target_compile_definitions(imgui PUBLIC IMGUI_DISABLE_OBSOLETE_FUNCTIONS)
# The menu feeds the pads itself (overlay.cpp, PollPads).
target_compile_definitions(imgui PRIVATE IMGUI_IMPL_WIN32_DISABLE_GAMEPAD)

# Ships as dinput8.dll next to the game's exe. The game imports DINPUT8.dll, so
# Windows loads this copy first; it forwards to the system one.
add_library(dw5overhaul SHARED
  src/core/dllmain.cpp
  src/core/log.cpp
  src/core/config.cpp
  src/core/diagnostics.cpp
  src/core/discord.cpp
  src/core/hooks.cpp
  src/core/settings.cpp
  src/core/window.cpp
  src/core/audio.cpp
  src/gfx/atlas.cpp
  src/gfx/device.cpp
  src/gfx/ex_device.cpp
  src/gfx/hdr.cpp
  src/gfx/hd_textures.cpp
  src/gfx/post_aa.cpp
  src/gfx/prompts.cpp
  src/game/antialias.cpp
  src/game/camera.cpp
  src/core/probe.cpp src/game/display.cpp src/game/layout.cpp src/game/wide_labels.cpp src/game/live.cpp
  src/game/engine.cpp
  src/game/distance.cpp
  src/game/effects.cpp
  src/game/startup.cpp
  src/game/data_files.cpp
  src/game/minimap.cpp
  src/game/shadows.cpp
  src/game/site.cpp
  src/game/timing.cpp
  src/game/frame_interp.cpp src/game/frame_rate.cpp
  src/menu/battle.cpp
  src/menu/camp.cpp
  src/menu/options.cpp
  src/menu/overlay.cpp
  src/modes/empires.cpp
  src/modes/keyboard.cpp
  src/modes/modes.cpp
  src/modes/parts.cpp
  src/modes/weapon.cpp
  src/modes/words.cpp
  src/text/font.cpp
  src/text/english.cpp
  src/text/hints.cpp
  src/text/labels.cpp
  src/text/names.cpp
  src/text/script.cpp
  src/text/strings.cpp
  src/input/dinput_proxy.cpp
  src/input/virtual_pad.cpp
  src/input/gamepad.cpp
  src/input/input_filter.cpp
  src/input/script_input.cpp
  src/exports.def)
target_include_directories(dw5overhaul PRIVATE src)
target_compile_definitions(dw5overhaul PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX DIRECTINPUT_VERSION=0x0800 _CRT_SECURE_NO_WARNINGS)
target_compile_options(dw5overhaul PRIVATE /W4 /permissive- /utf-8)
target_link_libraries(dw5overhaul PRIVATE SDL3::SDL3-static minhook imgui dxguid winmm gdi32 gdiplus)
target_link_options(dw5overhaul PRIVATE /ENTRY:DllEntry)  # core/dllmain.cpp
set_target_properties(dw5overhaul PROPERTIES OUTPUT_NAME dinput8)

# The edge smoothing shaders, compiled with the Windows SDK's fxc into byte-array headers.
file(GLOB FXC_CANDIDATES "C:/Program Files (x86)/Windows Kits/10/bin/10.*/x64")
list(SORT FXC_CANDIDATES ORDER DESCENDING)
find_program(FXC fxc PATHS "$ENV{WindowsSdkVerBinPath}/x64" ${FXC_CANDIDATES} REQUIRED)
set(SHADER_SRC ${CMAKE_CURRENT_SOURCE_DIR}/src/gfx/shaders)
set(SHADER_OUT ${CMAKE_CURRENT_BINARY_DIR}/shaders)
file(MAKE_DIRECTORY ${SHADER_OUT})
function(add_shader_pair source out entry name)
  add_custom_command(
    OUTPUT ${SHADER_OUT}/${out}_ps.h ${SHADER_OUT}/${out}_vs.h
    COMMAND ${FXC} /nologo /O3 /T ps_3_0 /E ${entry}PS /Vn ${name}PS /Fh ${SHADER_OUT}/${out}_ps.h ${SHADER_SRC}/${source}
    COMMAND ${FXC} /nologo /T vs_3_0 /E ${entry}VS /Vn ${name}VS /Fh ${SHADER_OUT}/${out}_vs.h ${SHADER_SRC}/${source}
    DEPENDS ${SHADER_SRC}/${source} ${SHADER_SRC}/smaa/SMAA.hlsl
    COMMENT "Compiling ${out} shaders")
  target_sources(dw5overhaul PRIVATE ${SHADER_OUT}/${out}_ps.h ${SHADER_OUT}/${out}_vs.h)
endfunction()
add_shader_pair(post_aa.hlsl post_aa Fxaa kPostAa)
foreach(pass Edge Blend Neighbor)
  add_shader_pair(smaa_passes.hlsl smaa_${pass} ${pass} kSmaa${pass})
endforeach()
# The HDR output is drawn by Direct3D 11.
add_custom_command(
  OUTPUT ${SHADER_OUT}/hdr_output_ps.h ${SHADER_OUT}/hdr_output_vs.h
  COMMAND ${FXC} /nologo /O3 /T ps_4_0 /E OutputPS /Vn kHdrOutputPS /Fh ${SHADER_OUT}/hdr_output_ps.h ${SHADER_SRC}/hdr_output.hlsl
  COMMAND ${FXC} /nologo /O3 /T vs_4_0 /E OutputVS /Vn kHdrOutputVS /Fh ${SHADER_OUT}/hdr_output_vs.h ${SHADER_SRC}/hdr_output.hlsl
  DEPENDS ${SHADER_SRC}/hdr_output.hlsl
  COMMENT "Compiling hdr_output shaders")
target_sources(dw5overhaul PRIVATE ${SHADER_OUT}/hdr_output_ps.h ${SHADER_OUT}/hdr_output_vs.h)
target_include_directories(dw5overhaul PRIVATE ${SHADER_OUT})

# Drives the built DLL through DirectInput the way the game does, without the game.
# Not part of a normal build: ESET quarantined it on 2026-12-24. Build it by name (--target pad_test)
# only once the antivirus has been told about it by the owner of the computer.
add_executable(pad_test EXCLUDE_FROM_ALL tests/pad_test.cpp)
target_compile_definitions(pad_test PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX DIRECTINPUT_VERSION=0x0800 _CRT_SECURE_NO_WARNINGS)
target_compile_options(pad_test PRIVATE /W4 /permissive- /utf-8)
target_link_libraries(pad_test PRIVATE dxguid user32)
add_dependencies(pad_test dw5overhaul)

# Runs the line breaking and font over a list of strings: how many lines they need, and a picture.
# Not part of a normal build either: it vanished on 2026-12-24 right after it was built, as the others did.
add_executable(text_test EXCLUDE_FROM_ALL tests/text_test.cpp src/text/font.cpp)
target_include_directories(text_test PRIVATE src)
target_compile_definitions(text_test PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)
target_compile_options(text_test PRIVATE /W4 /permissive- /utf-8)
target_link_libraries(text_test PRIVATE gdi32)

# The replacement of the game's sprintf, without the game.
add_executable(strings_test tests/strings_test.cpp)
target_include_directories(strings_test PRIVATE src)
target_compile_definitions(strings_test PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)
target_compile_options(strings_test PRIVATE /W4 /permissive- /utf-8)

# The lost modes of Xtreme Legends: name screen, menu rows and file numbers, without the game.
add_executable(modes_test tests/modes_test.cpp src/modes/keyboard.cpp src/modes/parts.cpp src/modes/weapon.cpp src/modes/words.cpp)
target_include_directories(modes_test PRIVATE src)
target_compile_definitions(modes_test PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)
target_compile_options(modes_test PRIVATE /W4 /permissive- /utf-8)

# Starting and coming back from Empires, with a stand-in for it; the windows are never shown.
add_executable(empires_test tests/empires_test.cpp)
target_include_directories(empires_test PRIVATE src)
target_compile_definitions(empires_test PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)
target_compile_options(empires_test PRIVATE /W4 /permissive- /utf-8)
target_link_libraries(empires_test PRIVATE user32)

# Holding the sound while the game is paused, on silent buffers.
add_executable(audio_test tests/audio_test.cpp src/core/config.cpp src/core/hooks.cpp src/core/log.cpp src/core/settings.cpp)
target_include_directories(audio_test PRIVATE src)
target_compile_definitions(audio_test PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)
target_compile_options(audio_test PRIVATE /W4 /permissive- /utf-8)
target_link_libraries(audio_test PRIVATE minhook user32)
# The script for the Japanese voices, on every US line of the battles.
add_executable(script_test tests/script_test.cpp src/text/strings.cpp src/core/config.cpp src/core/hooks.cpp src/core/log.cpp src/core/settings.cpp)
target_include_directories(script_test PRIVATE src)
target_compile_definitions(script_test PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)
target_compile_options(script_test PRIVATE /W4 /permissive- /utf-8)
target_link_libraries(script_test PRIVATE minhook user32)
# Recorded frames through the layout of the menus.
add_executable(layout_view tests/layout_view.cpp src/game/layout.cpp src/game/wide_labels.cpp)
target_include_directories(layout_view PRIVATE src)
target_compile_definitions(layout_view PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS)
target_compile_options(layout_view PRIVATE /W4 /permissive- /utf-8)

# The arithmetic of the camera, the display and the shadows, on made-up game data. No window, no Direct3D.
set(ENGINE_PARTS src/core/config.cpp src/core/hooks.cpp src/core/log.cpp src/core/settings.cpp src/game/site.cpp
  src/game/live.cpp src/gfx/device.cpp tests/no_audio.cpp src/core/probe.cpp src/game/layout.cpp src/game/wide_labels.cpp src/menu/battle.cpp)
add_executable(engine_test tests/engine_test.cpp src/gfx/ex_device.cpp tests/no_hdr.cpp ${ENGINE_PARTS})
# The edge smoothing on a drawn picture. Uses the graphics card and a window that is never shown.
add_executable(aa_test tests/aa_test.cpp src/gfx/post_aa.cpp ${ENGINE_PARTS} ${SHADER_OUT}/post_aa_ps.h)
target_include_directories(aa_test PRIVATE ${SHADER_OUT})
add_dependencies(aa_test dw5overhaul)  # makes the shader headers
foreach(t engine_test aa_test)
  target_include_directories(${t} PRIVATE src)
  target_compile_definitions(${t} PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)
  target_compile_options(${t} PRIVATE /W4 /permissive- /utf-8)
  target_link_libraries(${t} PRIVATE minhook d3d9 user32 winmm)
endforeach()
# At the game's own address, so that an empty array of the test lies where the game keeps its data.
target_link_options(engine_test PRIVATE /DYNAMICBASE:NO /FIXED /BASE:0x400000)
# The unlocked frame rate, in the same way; it also stands in for functions near the start of the game's code.
add_executable(frame_test tests/frame_test.cpp ${ENGINE_PARTS})
target_include_directories(frame_test PRIVATE src)
target_compile_definitions(frame_test PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)
target_compile_options(frame_test PRIVATE /W4 /permissive- /utf-8)
target_link_libraries(frame_test PRIVATE minhook d3d9 user32 winmm)
target_link_options(frame_test PRIVATE /DYNAMICBASE:NO /FIXED /BASE:0x300000)

# The same DLL with extra settings on every page and a battle that is always on, for looking at
# the menu without the game (device_test). Never shipped: --target menu_demo
get_target_property(_sources dw5overhaul SOURCES)
list(REMOVE_ITEM _sources src/menu/battle.cpp)
add_library(menu_demo SHARED EXCLUDE_FROM_ALL ${_sources} tests/menu_demo.cpp)
foreach(_p INCLUDE_DIRECTORIES COMPILE_DEFINITIONS COMPILE_OPTIONS LINK_LIBRARIES LINK_OPTIONS)
  get_target_property(_v dw5overhaul ${_p})
  set_target_properties(menu_demo PROPERTIES ${_p} "${_v}")
endforeach()
set_target_properties(menu_demo PROPERTIES OUTPUT_NAME dinput8 RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/demo
  ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/demo)

# Direct3D 9 in a window of its own, through the DLL's device hooks.
add_executable(device_test tests/device_test.cpp)
target_compile_definitions(device_test PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX DIRECTINPUT_VERSION=0x0800 _CRT_SECURE_NO_WARNINGS)
target_compile_options(device_test PRIVATE /W4 /permissive- /utf-8)
target_link_libraries(device_test PRIVATE d3d9 dxguid user32 gdi32)
add_dependencies(device_test dw5overhaul)

# The menu and the keyboard filter with no window, graphics device or game; pictures drawn by the processor.
add_executable(menu_test tests/menu_test.cpp tests/menu_demo.cpp src/core/config.cpp src/core/log.cpp src/core/settings.cpp
  src/input/input_filter.cpp src/menu/options.cpp)
target_include_directories(menu_test PRIVATE src)
target_compile_definitions(menu_test PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX DIRECTINPUT_VERSION=0x0800 _CRT_SECURE_NO_WARNINGS)
target_compile_options(menu_test PRIVATE /W4 /permissive- /utf-8)
target_link_libraries(menu_test PRIVATE imgui dxguid user32 gdi32)
set_target_properties(menu_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/menu_test)  # writes an ini beside itself
