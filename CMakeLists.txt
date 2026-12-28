# Mega Man Unlimited, native port. Run through tools/build.py (or make), which
# first translates the game and gets SDL2 and the Python packages; see README.md.
cmake_minimum_required(VERSION 3.24)
project(mmu_recomp VERSION 1.1 LANGUAGES C CXX)

set(MMU_GAME_DIR "${CMAKE_SOURCE_DIR}/game" CACHE PATH "Original game folder (MMU.exe, its DLLs, Assets/)")
find_program(MMU_PYTHON NAMES python3 python REQUIRED)  # with tools/recomp/requirements.txt

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT EXISTS "${MMU_GAME_DIR}/MMU.exe")
  message(FATAL_ERROR "MMU.exe is not in ${MMU_GAME_DIR}. Copy the original game there first (game/README.md).")
endif()

# ---- SDL2: from the console toolchain file, or the installed/static package.
add_library(mmu_sdl INTERFACE)
if(MMU_CONSOLE_LIBS)
  target_link_libraries(mmu_sdl INTERFACE ${MMU_CONSOLE_LIBS})
else()
  find_package(SDL2 REQUIRED CONFIG)
  if(TARGET SDL2::SDL2)
    target_link_libraries(mmu_sdl INTERFACE SDL2::SDL2)
  else()
    target_link_libraries(mmu_sdl INTERFACE SDL2::SDL2-static)
  endif()
endif()

# ---- The game: MMU.exe and its DLLs, translated to C by tools/recomp/lift.py,
# which tools/build.py runs once for all platforms. The C files come from your
# own copy of the game and never leave the build folder.
set(RECOMP tools/recomp)
set(GEN "${CMAKE_SOURCE_DIR}/build/gen")
file(GLOB GEN_SOURCES "${GEN}/recomp_*.c")
if(NOT GEN_SOURCES)
  message(FATAL_ERROR "The translated game is not in ${GEN}. Build with tools/build.py (or make).")
endif()

add_library(mmu_game STATIC ${GEN_SOURCES})
target_include_directories(mmu_game PUBLIC src/include "${GEN}")
# -fwrapv: x86 integers wrap. -ffp-contract=off: no fused multiply-add, so
# floating-point results are the same on every CPU.
target_compile_options(mmu_game PRIVATE -w -O2 -fwrapv -fno-strict-aliasing -ffp-contract=off)

# ---- Files made from the game's own art and from src/shaders.
set(FONT_HEADER "${CMAKE_BINARY_DIR}/mmu_font.h")
add_custom_command(OUTPUT "${FONT_HEADER}"
  COMMAND ${MMU_PYTHON} "${CMAKE_SOURCE_DIR}/${RECOMP}/extract_font.py" "${MMU_GAME_DIR}" "${FONT_HEADER}"
  DEPENDS ${RECOMP}/extract_font.py
  COMMENT "Extracting the game's font"
  VERBATIM)

set(SHADER_HEADER "${CMAKE_BINARY_DIR}/postfx_shaders.h")
set(text "// Generated from src/shaders by CMake.\n#pragma once\n")
foreach(pair Pixel:pixel Crt:crt Lcd:lcd Dmg:dmg)
  string(REGEX MATCH "(.*):(.*)" _ "${pair}")
  set(name "${CMAKE_MATCH_1}")
  set(glsl "src/shaders/${CMAKE_MATCH_2}-perfect.glsl")
  file(READ "${glsl}" code)
  string(APPEND text "static const char* const kShader${name} = R\"mmuglsl(${code})mmuglsl\";\n")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${glsl}")
endforeach()
file(WRITE "${SHADER_HEADER}.tmp" "${text}")
file(COPY_FILE "${SHADER_HEADER}.tmp" "${SHADER_HEADER}" ONLY_IF_DIFFERENT)

# ---- Dear ImGui (port menu)
add_library(mmu_imgui STATIC
  third_party/imgui/imgui.cpp
  third_party/imgui/imgui_draw.cpp
  third_party/imgui/imgui_tables.cpp
  third_party/imgui/imgui_widgets.cpp
  third_party/imgui/backends/imgui_impl_sdl2.cpp
  third_party/imgui/backends/imgui_impl_sdlrenderer2.cpp)
target_include_directories(mmu_imgui SYSTEM PUBLIC third_party/imgui third_party/imgui/backends)
target_compile_definitions(mmu_imgui PUBLIC IMGUI_DISABLE_DEMO_WINDOWS IMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS)
target_link_libraries(mmu_imgui PUBLIC mmu_sdl)

# ---- Runtime. An OBJECT library, so that its functions always replace the
# weak stand-ins in recomp_import_stubs.c.
add_library(mmu_runtime OBJECT
  src/runtime.c
  src/heap.c
  src/imports_kernel32.cpp
  src/imports_sdl.cpp
  src/imports_debug.cpp
  src/log.cpp
  src/patches.cpp
  src/fast_draw.cpp
  src/postfx.cpp
  src/port_menu.cpp
  src/native_text.cpp
  src/missing_game.cpp
  src/pad_names.cpp
  "${FONT_HEADER}")
target_include_directories(mmu_runtime PUBLIC src "${CMAKE_BINARY_DIR}")
if(MMU_CONSOLE MATCHES "^ps[45]$")
  target_sources(mmu_runtime PRIVATE src/playstation.c)
endif()
if(MMU_CONSOLE STREQUAL "ps4")
  target_sources(mmu_runtime PRIVATE src/ps4_heap.c)
endif()
target_link_libraries(mmu_runtime PUBLIC mmu_game mmu_imgui mmu_sdl)

# ---- Program
add_executable(mmu_recomp src/main.cpp)
target_link_libraries(mmu_recomp PRIVATE mmu_runtime)
if(MINGW)
  # Windows object files never take weak functions out of a library.
  target_link_libraries(mmu_recomp PRIVATE "$<LINK_LIBRARY:WHOLE_ARCHIVE,mmu_game>")
  target_link_options(mmu_recomp PRIVATE -static -Wl,--allow-multiple-definition)
  set_target_properties(mmu_recomp PROPERTIES WIN32_EXECUTABLE ON)
  if(TARGET SDL2::SDL2main)
    target_link_libraries(mmu_recomp PRIVATE SDL2::SDL2main)
  endif()
elseif(MMU_CONSOLE STREQUAL "ps4")
  target_link_options(mmu_recomp PRIVATE ${MMU_PS4_LINK_OPTIONS})
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  target_link_options(mmu_recomp PRIVATE -static-libgcc -static-libstdc++)
endif()

# The same code as a shared library, for tools/recomp/difftest.py.
if(NOT CMAKE_CROSSCOMPILING)
  set_target_properties(mmu_game mmu_imgui mmu_runtime PROPERTIES POSITION_INDEPENDENT_CODE ON)
  add_library(mmu_recomp_testlib SHARED EXCLUDE_FROM_ALL)
  target_link_libraries(mmu_recomp_testlib PRIVATE mmu_runtime)
  set_target_properties(mmu_recomp_testlib PROPERTIES LINKER_LANGUAGE CXX)
endif()

# ---- Switch and Switch 2: pack the program into a homebrew .nro.
if(MMU_CONSOLE MATCHES "^switch")
  find_program(ELF2NRO elf2nro HINTS "${DEVKITPRO}/tools/bin" REQUIRED)
  find_program(NACPTOOL nacptool HINTS "${DEVKITPRO}/tools/bin" REQUIRED)
  set(NACP "${CMAKE_BINARY_DIR}/mmu_recomp.nacp")
  set(ICON "${CMAKE_BINARY_DIR}/icon.jpg")
  add_custom_command(OUTPUT "${NACP}"
    COMMAND ${NACPTOOL} --create "Mega Man Unlimited" "MegaPhilX (port by mysterypaint)" "${PROJECT_VERSION}" "${NACP}"
    DEPENDS CMakeLists.txt
    VERBATIM)
  add_custom_command(OUTPUT "${ICON}"
    COMMAND ${MMU_PYTHON} "${CMAKE_SOURCE_DIR}/${RECOMP}/extract_icon.py" "${MMU_GAME_DIR}" "${ICON}"
            || ${CMAKE_COMMAND} -E copy "${MMU_CONSOLE_ICON}" "${ICON}"
    DEPENDS ${RECOMP}/extract_icon.py
    COMMENT "Making the icon"
    VERBATIM)
  add_custom_command(OUTPUT "${CMAKE_BINARY_DIR}/mmu_recomp.nro"
    COMMAND ${ELF2NRO} $<TARGET_FILE:mmu_recomp> "${CMAKE_BINARY_DIR}/mmu_recomp.nro" --icon=${ICON} --nacp=${NACP}
    DEPENDS mmu_recomp "${NACP}" "${ICON}"
    COMMENT "Packing mmu_recomp.nro"
    VERBATIM)
  add_custom_target(mmu_nro ALL DEPENDS "${CMAKE_BINARY_DIR}/mmu_recomp.nro")
endif()

# ---- PS4: an installable package. PS5: the program without debugging symbols.
if(MMU_CONSOLE MATCHES "^ps[45]$")
  set(ICON "${CMAKE_BINARY_DIR}/icon0.png")
  add_custom_command(OUTPUT "${ICON}"
    COMMAND ${MMU_PYTHON} "${CMAKE_SOURCE_DIR}/${RECOMP}/extract_icon.py" "${MMU_GAME_DIR}" "${ICON}"
    DEPENDS ${RECOMP}/extract_icon.py
    COMMENT "Making the icon"
    VERBATIM)
  if(MMU_CONSOLE STREQUAL "ps4")
    set(PACKED "${CMAKE_BINARY_DIR}/mmu_recomp.pkg")
    add_custom_command(OUTPUT "${PACKED}"
      COMMAND ${MMU_PYTHON} "${CMAKE_SOURCE_DIR}/tools/ps4_package.py" $<TARGET_FILE:mmu_recomp> "${ICON}" "${PACKED}"
              --version "${PROJECT_VERSION}"
      DEPENDS mmu_recomp "${ICON}" tools/ps4_package.py CMakeLists.txt
      COMMENT "Packing mmu_recomp.pkg"
      VERBATIM)
  else()
    set(PACKED "${CMAKE_BINARY_DIR}/eboot.elf")
    add_custom_command(OUTPUT "${PACKED}"
      COMMAND ${CMAKE_STRIP} --strip-all -o "${PACKED}" $<TARGET_FILE:mmu_recomp>
      DEPENDS mmu_recomp
      COMMENT "Making eboot.elf"
      VERBATIM)
  endif()
  add_custom_target(mmu_packed ALL DEPENDS "${PACKED}" "${ICON}")
endif()
