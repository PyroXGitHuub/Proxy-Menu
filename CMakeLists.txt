# Proxy Menu - Windows build (MSVC x64). Everything is built from the source in this folder:
# no download during the build. Run BAUEN.cmd instead of calling CMake by hand.
#
# Based on CocoGameOver Menu 2.4.3 (GPL-3.0-or-later) and ScriptHook VI. See LICENSE and paket\LIESMICH.txt.
cmake_minimum_required(VERSION 3.24)
project(proxy_menu VERSION 1.4.0 LANGUAGES C CXX)
if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "Needs Visual Studio (MSVC) x64")
endif()

set(SHVI ${CMAKE_CURRENT_LIST_DIR}/third_party/scripthook-vi)
set(TP ${CMAKE_CURRENT_LIST_DIR}/third_party)
set(SHVI_BUILD_SIM OFF CACHE BOOL "" FORCE)
set(SHVI_PLATFORM win64 CACHE STRING "" FORCE)
include(${SHVI}/sdk/cmake/ShviMod.cmake)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 11)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")  # static CRT: nothing else to install
add_compile_definitions(WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
add_compile_options($<$<COMPILE_LANGUAGE:CXX>:/permissive-> $<$<COMPILE_LANGUAGE:C,CXX>:/utf-8>)
add_compile_options($<$<AND:$<CONFIG:Release>,$<COMPILE_LANGUAGE:C,CXX>>:/Zi>)
set(REL_PDB "$<$<CONFIG:Release>:/DEBUG;/OPT:REF;/OPT:ICF>")

# ---- MinHook (third_party/minhook, v1.3.4)
add_library(minhook STATIC ${TP}/minhook/src/buffer.c ${TP}/minhook/src/hook.c ${TP}/minhook/src/trampoline.c
                           ${TP}/minhook/src/hde/hde64.c)
target_include_directories(minhook PUBLIC ${TP}/minhook/include)
target_compile_options(minhook PRIVATE /W0)

# ---- Dear ImGui (third_party/imgui, v1.93.0)
add_library(imgui STATIC ${TP}/imgui/imgui.cpp ${TP}/imgui/imgui_draw.cpp ${TP}/imgui/imgui_tables.cpp
                         ${TP}/imgui/imgui_widgets.cpp ${TP}/imgui/backends/imgui_impl_dx12.cpp)
target_include_directories(imgui PUBLIC ${TP}/imgui ${TP}/imgui/backends)
target_compile_definitions(imgui PUBLIC IMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS IMGUI_DISABLE_OBSOLETE_FUNCTIONS)
target_compile_options(imgui PRIVATE /W0)

# ---- ScriptHook VI core (same targets as its own CMakeLists.txt)
add_library(shvi_core_lib STATIC
  ${SHVI}/src/core/log.cpp ${SHVI}/src/core/pe.cpp ${SHVI}/src/core/pattern.cpp ${SHVI}/src/core/crossmap.cpp
  ${SHVI}/src/core/invoker.cpp ${SHVI}/src/core/fiber_scheduler.cpp ${SHVI}/src/core/online_guard.cpp
  ${SHVI}/src/core/probes.cpp ${SHVI}/src/core/denylist.cpp ${SHVI}/src/core/native_table.cpp
  ${SHVI}/src/core/trampoline.cpp ${SHVI}/src/core/title_finder.cpp ${SHVI}/src/engine/draw.cpp)
target_include_directories(shvi_core_lib PUBLIC ${SHVI}/src ${SHVI}/sdk/include)
target_link_libraries(shvi_core_lib PUBLIC shell32)
add_library(shvi_overlay STATIC ${SHVI}/src/core/overlay_d3d12.cpp ${SHVI}/src/core/overlay_vtables.cpp)
target_link_libraries(shvi_overlay PUBLIC shvi_core_lib minhook imgui d3d12 dxgi d3dcompiler)
add_library(shvi_profiles STATIC ${SHVI}/src/games/gta6/gta6_profile.cpp)
target_link_libraries(shvi_profiles PUBLIC shvi_core_lib minhook)
add_library(shvi_crash_guard STATIC ${SHVI}/src/crash/crash_guard.cpp)
target_include_directories(shvi_crash_guard PUBLIC ${SHVI}/src)
target_link_libraries(shvi_crash_guard PUBLIC minhook)
add_executable(shvi_crash WIN32 ${SHVI}/src/crash/crash_main.cpp)
target_include_directories(shvi_crash PRIVATE ${SHVI}/src)
target_link_libraries(shvi_crash PRIVATE dbghelp psapi shell32)
add_library(shvi_core SHARED ${SHVI}/src/core/core_main.cpp)
target_link_libraries(shvi_core PRIVATE shvi_profiles shvi_overlay shvi_crash_guard)
add_dependencies(shvi_core shvi_crash)
target_link_options(shvi_core PRIVATE "${REL_PDB}")
target_link_options(shvi_crash PRIVATE "${REL_PDB}")

# ---- loader for Vodka's mods\ folder (beside vodka.exe)
add_library(proxy_loader SHARED src/loader/proxy_loader.cpp)
set_target_properties(proxy_loader PROPERTIES OUTPUT_NAME ProxyMenu)

# ---- the menu
shvi_add_mod(proxy_menu SOURCES src/proxy_menu.cpp src/proxy_wallet.cpp INCLUDES ${SHVI}/samples/trainer NO_INSTALL)

# Release binaries name only their .pdb file, never the folder they were built in (no local paths in a shared build)
foreach(_t shvi_core shvi_crash proxy_menu)
  target_link_options(${_t} PRIVATE "$<$<CONFIG:Release>:/PDBALTPATH:$<TARGET_PDB_FILE_NAME:${_t}>>")
endforeach()
