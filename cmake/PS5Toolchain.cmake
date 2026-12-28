# PlayStation 5 homebrew: ps5-payload-sdk, which needs Clang and LLD.
# tools/build.py downloads the SDK and sets both variables.
if(NOT EXISTS "$ENV{PS5_PAYLOAD_SDK}/toolchain/prospero.cmake" OR NOT EXISTS "$ENV{LLVM_CONFIG}")
  message(FATAL_ERROR "Set PS5_PAYLOAD_SDK and LLVM_CONFIG, or build with tools/build.py ps5.")
endif()
include("$ENV{PS5_PAYLOAD_SDK}/toolchain/prospero.cmake")
set(CMAKE_VERBOSE_MAKEFILE OFF CACHE BOOL "" FORCE)
set(MMU_CONSOLE ps5)
