# Nintendo Switch 2 (devkitPro: devkitA64, libounce, OunceVK, switch-sdl2).
include("${CMAKE_CURRENT_LIST_DIR}/SwitchCommon.cmake")

set(MMU_CONSOLE switch2)
# - portlibs/switch2 must come before portlibs/switch: its small libEGL.a
#   (OunceVK) has to win over the full Mesa one, which does not link here.
# - SDL2 for the first Switch works unchanged with libounce.
# - The symbols are in libounce.a; its libnx.a is an empty stand-in.
mmu_switch_toolchain(
  SDK      libounce
  CPU      -mcpu=cortex-a78c+crypto
  DEFINES  -D__SWITCH__ -D__SWITCH2__
  PORTLIBS switch2 switch
  LIBS     SDL2 ounce EGL)
