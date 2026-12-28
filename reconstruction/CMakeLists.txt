# The earlier hand-written reconstruction (see README.md). It is separate from
# the port in the folder above and shares only its game folder and Dear ImGui.
cmake_minimum_required(VERSION 3.24)
project(mmu_reconstruction LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

set(MMU_IMGUI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/imgui")
set(MMU_ASSET_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../game/Assets" CACHE PATH "Path to the original .mmu assets")
set(MMU_ROMFS_DIR "" CACHE PATH "Directory embedded as console romfs (advanced; prefer MMU_PAK)")
set(MMU_PAK "" CACHE FILEPATH "assets.pak to embed in the console .nro")

# MMU_CONSOLE and its libraries come from ../cmake/Switch{1,2}Toolchain.cmake.
if(MMU_CONSOLE)
  set(MMU_SWITCH ON)
  set(MMU_SDL2_LIBRARIES ${MMU_CONSOLE_LIBS})
  if(MMU_ROMFS_DIR OR MMU_PAK)
    set(MMU_ASSET_DIR "romfs:/")
  endif()
else()
  set(MMU_SWITCH OFF)
  find_package(SDL2 REQUIRED CONFIG)
  if(NOT TARGET SDL2::SDL2)
    add_library(SDL2::SDL2 INTERFACE IMPORTED GLOBAL)
    target_link_libraries(SDL2::SDL2 INTERFACE SDL2::SDL2-static)
  endif()
endif()

add_subdirectory(core)
if(NOT CMAKE_CROSSCOMPILING)
  add_subdirectory(tools)  # the asset baker runs on this computer
endif()
add_subdirectory(platform/sdl2)
