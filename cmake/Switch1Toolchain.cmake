# Nintendo Switch (devkitPro: devkitA64, libnx, switch-sdl2, switch-mesa).
include("${CMAKE_CURRENT_LIST_DIR}/SwitchCommon.cmake")

set(MMU_CONSOLE switch)
mmu_switch_toolchain(
  SDK      libnx
  CPU      -march=armv8-a+crc+crypto -mtune=cortex-a57
  DEFINES  -D__SWITCH__
  PORTLIBS switch
  LIBS     SDL2 GLESv2 EGL glapi drm_nouveau nx)
