# PlayStation 4 homebrew: the OpenOrbis SDK, with Clang and LLD.
# tools/build.py downloads the SDK and sets both variables.
set(_sdk "$ENV{OO_PS4_TOOLCHAIN}")
set(_llvm "$ENV{MMU_LLVM_BIN}")
if(NOT EXISTS "${_sdk}/link.x" OR NOT EXISTS "${_llvm}/clang")
  message(FATAL_ERROR "Set OO_PS4_TOOLCHAIN and MMU_LLVM_BIN, or build with tools/build.py ps4.")
endif()

set(MMU_CONSOLE ps4)
set(PS5 TRUE)  # SDL2: cmake/playstation-sdl.patch adds PS4 to its PS5 code
# The SDK has the first, but on Linux system calls, and not the second.
set(SDL_PTHREADS_SEM OFF CACHE BOOL "")
set(HAVE_PTHREAD_SETNAME_NP FALSE CACHE BOOL "")
set(CMAKE_SYSTEM_NAME FreeBSD)
set(CMAKE_SYSTEM_VERSION 12)
set(CMAKE_SYSTEM_PROCESSOR x86_64)

set(CMAKE_C_COMPILER   "${_llvm}/clang")
set(CMAKE_CXX_COMPILER "${_llvm}/clang++")
set(CMAKE_AR           "${_llvm}/llvm-ar")
set(CMAKE_RANLIB       "${_llvm}/llvm-ranlib")
set(CMAKE_C_COMPILER_TARGET   x86_64-pc-freebsd12-elf)
set(CMAKE_CXX_COMPILER_TARGET x86_64-pc-freebsd12-elf)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(BUILD_SHARED_LIBS OFF)

# btver2 is the PS4's processor (AMD Jaguar).
set(_flags "-D__ORBIS__ -march=btver2 -fPIC -funwind-tables -isysroot ${_sdk}")
set(CMAKE_C_FLAGS_INIT   "${_flags} -isystem ${_sdk}/include")
# Clang defines _GNU_SOURCE for C++ on Linux; the SDK's Linux headers expect it.
set(CMAKE_CXX_FLAGS_INIT "${_flags} -D_GNU_SOURCE -nostdinc++ -isystem ${_sdk}/include/c++/v1 -isystem ${_sdk}/include")

# The SDK's linker script leaves out sections with a suffix (.data.name,
# .init_array.100): the console would start with those variables zeroed and
# those constructors not run.
file(READ "${_sdk}/link.x" _script)
foreach(_name data tdata tbss)
  string(REPLACE "*(.${_name})" "*(.${_name} .${_name}.*)" _script "${_script}")
endforeach()
string(REPLACE "*(.init_array)" "KEEP(*(SORT_BY_INIT_PRIORITY(.init_array.*))); KEEP(*(.init_array))"
       _script "${_script}")
if(NOT _script MATCHES "SORT_BY_INIT_PRIORITY" OR NOT _script MATCHES "[.]data [.]data[.]")
  message(FATAL_ERROR "${_sdk}/link.x is not the expected version.")
endif()
set(_script_file "${CMAKE_BINARY_DIR}/ps4-link.x")
file(WRITE "${_script_file}.tmp" "${_script}")
file(COPY_FILE "${_script_file}.tmp" "${_script_file}" ONLY_IF_DIFFERENT)

set(_link "\"${_llvm}/ld.lld\" -m elf_x86_64 -pie --script \"${_script_file}\" --eh-frame-hdr <LINK_FLAGS> <OBJECTS>")
string(APPEND _link " -o <TARGET> \"-L${_sdk}/lib\" <LINK_LIBRARIES> -lSceSysmodule -lSceCommonDialog -lkernel -lc -lc++ \"${_sdk}/lib/crt1.o\"")
set(CMAKE_C_LINK_EXECUTABLE "${_link}")
set(CMAKE_CXX_LINK_EXECUTABLE "${_link}")
# Functions that src/playstation.c corrects.
set(MMU_PS4_LINK_OPTIONS --wrap=clock_gettime --wrap=pthread_once --wrap=exit)

set(CMAKE_FIND_ROOT_PATH "${_sdk}")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE BOTH)
