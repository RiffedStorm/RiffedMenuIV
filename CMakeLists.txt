cmake_minimum_required(VERSION 3.20)
project(RiffedMenuIV C CXX)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
    message(FATAL_ERROR "GTA IV is 32-bit. Configure with -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-i686.cmake")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

set(IMGUI_DIR   ${CMAKE_SOURCE_DIR}/external/imgui)
set(MINHOOK_DIR ${CMAKE_SOURCE_DIR}/external/minhook)

add_library(minhook STATIC
    ${MINHOOK_DIR}/src/buffer.c
    ${MINHOOK_DIR}/src/hook.c
    ${MINHOOK_DIR}/src/trampoline.c
    ${MINHOOK_DIR}/src/hde/hde32.c)
target_include_directories(minhook PUBLIC ${MINHOOK_DIR}/include)

add_library(imgui STATIC
    ${IMGUI_DIR}/imgui.cpp
    ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp
    ${IMGUI_DIR}/backends/imgui_impl_dx9.cpp
    ${IMGUI_DIR}/backends/imgui_impl_win32.cpp)
target_include_directories(imgui PUBLIC ${IMGUI_DIR} ${IMGUI_DIR}/backends)
target_compile_definitions(imgui PUBLIC IMGUI_DISABLE_OBSOLETE_FUNCTIONS)

# Three outputs:
#   RiffedMenuIV.asi (dev loader) + RiffedMenuIV-core.dll (menu, features; hot-reloadable)
#   release/RiffedMenuIV.asi: both halves in one file, no hot reload - what gets shared
# See src/core_api.h for the split.
set(LOADER_SOURCES src/main.cpp src/log.cpp src/hooks.cpp src/loader.cpp src/sh_thread.cpp)
set(WARNINGS -Wall -Wextra -Wno-unused-parameter -Wno-cast-function-type)
# Fully static runtime -> only system DLLs that Proton/Windows already ship.
set(STATIC_LINK -static -static-libgcc -static-libstdc++ -Wl,--enable-stdcall-fixup)

add_library(core_objs OBJECT
    src/core.cpp
    src/scripthook.cpp
    src/game.cpp
    src/features.cpp
    src/menu.cpp
    src/config.cpp
    src/i18n.cpp
    src/theme.cpp
    src/widgets.cpp
    src/icons.cpp
    src/blur.cpp
    src/locations.cpp src/update.cpp
    src/mem.cpp src/mission.cpp
    src/missionpass.cpp
    src/missionreplay.cpp src/combat.cpp src/weapontune.cpp
    src/corehook.cpp src/esp.cpp)
target_link_libraries(core_objs PUBLIC imgui minhook)
target_compile_options(core_objs PRIVATE -Wa,-I${CMAKE_SOURCE_DIR}/assets/fonts ${WARNINGS})

add_library(RiffedMenuIV-core SHARED $<TARGET_OBJECTS:core_objs> src/log.cpp)
target_link_libraries(RiffedMenuIV-core PRIVATE imgui minhook d3d9 dwmapi gdi32 imm32 shell32 winhttp)
target_compile_options(RiffedMenuIV-core PRIVATE ${WARNINGS})
target_link_options(RiffedMenuIV-core PRIVATE ${STATIC_LINK})
set_target_properties(RiffedMenuIV-core PROPERTIES PREFIX "" OUTPUT_NAME "RiffedMenuIV-core")

add_library(RiffedMenuIV SHARED ${LOADER_SOURCES})
target_link_libraries(RiffedMenuIV PRIVATE minhook d3d9 dinput8 dxguid)
target_compile_options(RiffedMenuIV PRIVATE ${WARNINGS})
target_link_options(RiffedMenuIV PRIVATE ${STATIC_LINK})
set_target_properties(RiffedMenuIV PROPERTIES PREFIX "" OUTPUT_NAME "RiffedMenuIV" SUFFIX ".asi")

add_library(RiffedMenuIV-release SHARED ${LOADER_SOURCES} $<TARGET_OBJECTS:core_objs>)
target_compile_definitions(RiffedMenuIV-release PRIVATE RIFFED_SINGLE_FILE)
target_link_libraries(RiffedMenuIV-release PRIVATE imgui minhook d3d9 dinput8 dxguid dwmapi gdi32 imm32 shell32 winhttp)
target_compile_options(RiffedMenuIV-release PRIVATE ${WARNINGS})
target_link_options(RiffedMenuIV-release PRIVATE ${STATIC_LINK})
set_target_properties(RiffedMenuIV-release PROPERTIES PREFIX "" OUTPUT_NAME "RiffedMenuIV" SUFFIX ".asi"
                      LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/release RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/release
                      ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/release)
