# How the port works

`mmu_recomp` runs the original game logic: MMU.exe and the libraries it ships
are translated instruction by instruction into C (`tools/recomp/lift.py`) and
compiled for each platform. Only the operating system layer, some hot drawing
code and the port's own features are written by hand (`src/`). Building is
described in the [README](../README.md).

## Build

`tools/build.py` (`make` calls it) checks the game files, finds or makes a
Python with `tools/recomp/requirements.txt`, translates the game into
`build/gen` (once for all platforms, again when `lift.py` or the game changes;
it needs 5-6 GB of memory), builds a static SDL 2.32.10 from source (checked by
SHA-256, kept in `build/deps`) and runs CMake in `build/<platform>/`. The
generated C (about 29,000 functions in 48 files) is derived from your copy of
the game: never commit it. `CMAKE_BUILD_PARALLEL_LEVEL=n` limits the compiler
jobs.

| Platform | How |
|---|---|
| native | this computer's compiler; on Linux with the installed SDL2 |
| macos | arm64 + x86_64, macOS 11+ |
| linux | x86_64 cross build in Docker (`packaging/linux.Dockerfile`; also fast on Apple Silicon), glibc 2.31+, static libstdc++ |
| windows | MinGW-w64 cross build, one static .exe. COFF linkers mishandle weak symbols, so the import stubs are plain functions there and the runtime's definitions win (`--allow-multiple-definition`) |
| switch | devkitA64, libnx, Mesa (`cmake/Switch1Toolchain.cmake`) |
| switch2 | devkitA64, libounce, OunceVK (`cmake/Switch2Toolchain.cmake`) |
| ps4 | Clang + LLD 18 or later, OpenOrbis v0.5.4 (`cmake/PS4Toolchain.cmake`), packed by `tools/ps4_package.py` |
| ps5 | Clang + LLD 18 or later, ps5-payload-sdk v0.50 (`cmake/PS5Toolchain.cmake`) |

For PS4 and PS5, `build.py` downloads the SDK (checked by SHA-256) and SDL2 (a
fixed commit of ps5-payload-dev/SDL plus `cmake/playstation-sdl.patch`) into
`build/deps`, and links the LLVM programs into `build/deps/llvm`, because the
SDKs expect them in one folder. It searches Homebrew, `/usr/lib/llvm-*` and
`PATH`; `MMU_LLVM=<bin folder>` comes first.

Both Switch builds define `__SWITCH__` and share all code; only the toolchain
file differs. `--package` (`make dist`) adds the readme, the licences and an
empty `game` folder, and writes the archive to `dist/`. The version number is
in `CMakeLists.txt`. Original game files are never packaged, but the programs
contain code and small images (font, icon, prompts) derived from the game.

Desktop builds look for the game in `game/` next to the program, then next to
the program itself, then in `./game`; the first argument overrides that.

## PS4 and PS5

**State: both compile, link and pass the packaging tools' checks. Neither has
run on a console yet.** Things to look at first are marked (?).

`src/platform.h` names the platform (`MMU_PS4`, `MMU_PS5`, `MMU_PLAYSTATION`,
`MMU_ANY_CONSOLE`). Both consoles share SDL2's PS5 drivers for picture, sound
and controller; the patch adds PS4 under `#ifdef __ORBIS__`.

| | PS4 | PS5 |
|---|---|---|
| Started from | an installed package (`MMUR00001`) | the Homebrew Launcher (`homebrew.js`) |
| Data folder | `/data/mmu_recomp`, or `mmu_recomp` on a USB drive if the game is there | the program's folder |
| Guest memory | direct memory, 2 MiB pages | `mmap`, else direct memory |
| Frame buffers | 3, linear, 1920x1080 | 2, tiled, 1920x1080 |

The data folder holds `game/`, `mmu_port.ini`, `log.txt` and `boot.txt`; an
empty file `debug_log` in it turns on status lines and the profiler.

* **Picture**: SDL's software renderer; there is no GPU driver in SDL for these
  consoles. So there are no screen shaders, and the menu hides them. Scaling to
  1080p runs on the game's thread; its cost on PS4's slow cores is not measured (?).
* **PS4 corrections** (`src/playstation.c`, `src/ps4_heap.c`): OpenOrbis has
  Linux-style headers (musl), but many functions are the console's own, which
  come from FreeBSD. Corrected: clock numbers, `pthread_once_t`,
  `pthread_mutexattr_t` (in the SDL patch), the size in `struct stat`
  (`rt_stat_size`), and thread ids for the C++ runtime. `malloc` is dlmalloc on
  256 MiB of direct memory, since the SDK's own fails on retail consoles.
  `exit` asks the system to close the app. System modules are loaded before
  use: calling one that is not loaded ends the app without a message.
  Use `rt_stat_size`, not `st_size`, in new code.
* **Linking for PS4** uses the SDK's `link.x` with `.data.*`, `.tdata.*` and
  `.init_array.*` added; without them some variables start as zero.
* **Crashes**: signals print the guest call ring to `log.txt`, as on computers.

## Switch and Switch 2

The game folder is `sdmc:/switch/mmu_recomp/game/`. It must be writable
(settings and saves). The runtime allocates the whole guest space up front
(`RT_GUEST_SIZE`, ~1.4 GiB; the game peaks near 1 GiB), so run it with full
application memory (title override), not in applet mode.

**Logs** (`src/log.cpp`), in `sdmc:/switch/mmu_recomp/`:

* `log.txt`: everything the runtime and the game print (stdout line-buffered,
  stderr unbuffered on the same descriptor), rewritten on every launch and
  capped at 2000 lines so it never grows on a player's SD card (crash reports
  are always written).
* `boot.txt`: unbuffered, time-stamped breadcrumbs (start, applet type and
  memory, game loaded, heap exhausted, ExitProcess, crash), so a hard crash
  still shows how far the run got; rewritten per launch, 300 lines.
* **Developer logging**: create a file named `debug_log` next to the NRO.
  Then the line caps are off, a status line every 2 s (`RECOMP_STATUS=s`)
  gives frame/FPS, guest heap use, process memory and the current guest
  function, a sampling profiler prints the top guest functions every 10 s,
  and the NRO serves its log over the network (the console cannot run an FTP
  server next to the game): `nc <switch-ip> 28280` (or
  `tools/recomp/watch_switch_log.sh <switch-ip>`, which reconnects) streams the
  last 64 KiB and then every new line. The IP is printed in boot.txt. Players
  get none of this (no sockets are opened).
* Crashes: the libnx exception handler prints the PC/LR as NRO offsets
  (`aarch64-none-elf-addr2line -e build/<console>/mmu_recomp <offset>`),
  the fault address (also as a guest address), registers and the last 64
  guest function entries. Horizon may not deliver every fault to the process;
  then the breadcrumbs and the last status line are the evidence.
* Launched with `nxlink -s mmu_recomp.nro` (hbmenu netloader), stdout/stderr
  stream to the PC terminal instead of log.txt.

On the host, the same status lines are available with `RECOMP_STATUS=1`, the
profiler with `RECOMP_PROFILE=1`, and fatal signals print the guest call ring.

**Controls**: the game only reads joystick 0 through SDL events (0x440d30:
axes 0-2, hat 0 and buttons 0-9 become virtual keys 323-342; bindings in
`options.xopts` `<joystick-controls>`). On Switch the controller is presented
as a *virtual pad* whose button numbers match the game's factory defaults
(0x4fbb10, "RESTORE DEFAULT"):

| Switch | virtual | action |
|--------|---------|--------|
| B (south) | b1 | jump |
| Y (west) | b0 | fire |
| ZR | b2 | slide |
| L | b5 | next weapon (the game's "L Button") |
| R | b4 | previous weapon |
| + / − | b9 / b8 | start / select |
| A, X, ZL | b3, b6, b7 | free for remapping |
| D-pad / left stick | hat / axes 0-1 | move |

PS4 and PS5 use the same positions: Cross jump, Square fire, R2 slide, L1 / R1
weapons, OPTIONS start, touch pad button select. Button names and symbols come
from `src/pad_names.cpp`: Nintendo's on Switch, PlayStation's on PS4 and PS5; on
computers the port menu follows the connected controller (Xbox names for any
other make). Cross confirms and
Circle goes back, in the game's menus and in the port menu.

The `<joystick-controls>` in the SD copy of `options.xopts` must hold the
defaults (fire 331, jump 332, slide 333, previous 335, next 336, select 339,
start 340, right/left/up/down 323-326) or "RESTORE DEFAULT" must be chosen in
the options menu; in-game remapping works on top. `RECOMP_VIRTUAL_PAD=1`
enables the same layout on desktop (positional, e.g. Xbox A = jump);
otherwise desktop passes the raw SDL joystick through.

## Debugging

Environment variables:

| Variable | Effect |
|----------|--------|
| `RECOMP_SCREENSHOT=f.bmp`, `RECOMP_SCREENSHOT_AT=s` | save the presented frame (alpha channel is 0: view without alpha) |
| `RECOMP_QUIT_AFTER=s` | exit after `s` seconds of game time |
| `RECOMP_DUMPTEX=prefix`, `RECOMP_DUMPTEX_EVERY=n` / `_AT=n` | dump the game's own uploaded frame textures |
| `RECOMP_GLTRACE=1` | first calls of every emulated GL entry point |
| `RECOMP_TRACE_LOAD=1` | LoadLibrary / GetProcAddress |
| `RECOMP_AUDIO_STATS=1` | RMS of the mixed audio once per second |
| `RECOMP_TRACE_MIXER=1` | log Mix_LoadMUS_RW / Mix_PlayMusic / Mix_VolumeMusic |
| `RECOMP_LOCKSTEP=dir` | snapshot + trace for tools/recomp/lockstep.py |
| `RECOMP_STACK_NOTES=1` | functions returning with unbalanced ESP (expected for SEH helpers) |
| `RECOMP_PROFILE=1` | sampling profiler: top guest functions every 10 s |
| `RECOMP_ORIGINAL_DRAW=1` | use the translated original drawing code instead of `src/fast_draw.cpp` |
| `RECOMP_STAGE=n` | whichever stage is chosen, stage `n` starts (numbers: `reconstruction/docs/continue_stages.txt`; 4 Rainbow Man, 25 and 35 his rematches, 27 Comet Woman's) |
| `RECOMP_GOD=1` | infinite health |
| `RECOMP_FIXED_STEP=ms` | repeatable runs: every frame advances the clock by `ms`, as fast as the computer allows |
| `RECOMP_FRAME_HASH=file` | one line per frame with a hash of the picture |
| `RECOMP_FRAME_STATS=s` | every `s` seconds: CPU time per frame spent in the game (mean, 95th percentile, maximum) |
| `RECOMP_BENCH_GFX=1` | time the lifted SDL_gfx calls the game uses (filledTrigonRGBA, boxRGBA, zoomSurface) |
| `RECOMP_TRACE_STATES=1` | log every state change (`state: Select`), pad events and the A/B menu bindings |
| `RECOMP_AUTOPRESS=6,9,22:H,25:S,27:pad:b` | input script: tap keys (SDL key names, `up`/`down`/`esc`, default Return) or pad buttons, or click the mouse (`click:150x260`, window points), at those times (seconds); `right*90` holds a key for 90 frames |
| `RECOMP_FAKE_PAD=1` | attach a virtual game controller for `pad:` presses (with `RECOMP_VIRTUAL_PAD=1` for the game itself; `SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS=1` when the window has no focus) |
| `RECOMP_PAD_TEXT=switch` or `playstation`, `RECOMP_NO_KEYBOARD_MENU=1` | preview the consoles' wording / options menu on desktop |
| `SDL_RENDER_DRIVER=software` | draw as PS4 and PS5 do |

Faults print the last 64 function entries. Unknown indirect-call targets are
appended to `recomp_missing_entries.txt`; add them to
`tools/recomp/extra_entries.txt`.

### Tests

* `tools/recomp/compare_frames.py` plays stages with the original and the
  native drawing code and checks that every frame is identical. With
  `--baseline` it compares two builds. Run it after changing `fast_draw.cpp`.
* `tools/recomp/difftest.py` and `lockstep.py` compare translated functions
  with the original x86 code; see "Exactness".

## What is translated vs. shimmed

Translated (original machine code → C), rebased into a ~1.4 GiB guest address
space laid out like a 32-bit Windows process (`src/include/recomp/cpu.h`):
MMU.exe, msvcr90, msvcp90, SDL 1.2, SDL_gfx 2.0.24, SDL_image, SDL_mixer,
libogg/libvorbis/libvorbisfile (MinGW; their `msvcrt.dll` imports bind to the
translated msvcr90), and the shipped ogg/vorbis/vorbisfile DLLs.

Host shims (`src/imports_*.cpp`): KERNEL32 (files mapped to the game
folder via a virtual `C:\MMU`, heaps, TLS, code page 1252, time),
ADVAPI32/WINMM/USER32 bits, the OS-facing SDL 1.2 exports listed in
`SDL_SHIMMED` (window, events with 1.2 keysyms, joysticks, timing, audio
device), and the 18 OPENGL32 calls (texture upload + ortho quads on SDL2).

## Exactness

* x87 runs on IEEE doubles: the CRT sets 53-bit precision (`_PC_53`), so
  results are bit-identical; FCW rounding control is honoured.
* SSE2 (msvcr90 libm/memcpy) and MMX (SDL blitters) are translated; CPUID
  reports an SSE2 CPU like any machine running the game today.
* Flags are computed only where read (CFG liveness); semantics follow the SDM.
* `tools/recomp/difftest.py` compares translated functions against the
  original x86 under Unicorn (FPCW 0x27F): 400 MMU.exe functions and all
  testable libogg/libvorbis/libvorbisfile functions match
  (`--module <dll>` tests one DLL; needs `cmake --build ... --target mmu_recomp_testlib`).
* `tools/recomp/lockstep.py` replays one real call from a memory snapshot in
  both worlds and reports the first diverging function. Capture with
  `RECOMP_LOCKSTEP=<dir>` (currently wired to `Mix_LoadMUS_RW` in
  `imports_debug.cpp`; add other exports to `INTERPOSED` in lift.py). This
  found the `fxch st(i)` operand bug that silenced all Ogg music (1,224
  instructions were swapping ST(0) with itself).

## Known issues

* A few frames of the title screen flash before the logos; the original does
  not show them.
* The frame rate follows the display's vsync (120 Hz on ProMotion Macs). The
  game's logic uses real time, but a 60 Hz cap may be needed for exactness.

## Port changes

Deliberate differences from the Windows game, kept small and listed here.
Game-code changes are in `tools/recomp/lift.py`: `PATCHES` (byte patches
checked against the original bytes), `HOOKS` (a C function runs before an
address), `SKIP_HOOKS` (a C function may replace a whole function) and
`JUMP_HOOKS` (a C function may jump over a block). The C side is in
`src/patches.cpp`, `imports_sdl.cpp` and `fast_draw.cpp`.

* **Presentation** (`imports_sdl.cpp`): on Switch the window is created at the
  panel size (a game-sized window is upscaled by the system, blurry).
* **Scaling**: the game always draws its 256x224 view
  into a native-size target, placed per frame from the live DISPLAY SIZE value
  (`*[0x6c55d8]`): 1X-4X integer scale (clamped to what fits, centred), FULL
  fits the height with square pixels, WIDE (new value 6: clamp patch at
  0x4fc444, label hook at 0x4fb244) fills the screen. Desktop windows follow
  the option live, at the largest size up to it that fits the desktop.
* **Screen shaders** (`postfx.cpp`, `src/shaders`, MIT perfect-retroshaders,
  Switch / GLES2 only), the modes and colour filters of OpenHCL-Switch2
  (scanlines, CRT tube, pixel grid, DMG / GBC LCD, SMS TV; GB / SGB palettes),
  with live parameter tuning in the port menu; saved in `mmu_port.ini`
  (`shader=`, `filter=`, `shader_param=`, `master_volume=`).
* **Menus**: A confirms (menu action 0x1d) and B cancels (0x26), added to the
  input manager *[0x6c55fc] after the default bindings, after options.xopts
  is applied, and after the mapping screens rebind a button (they rebind
  every action of the old button, which could drop these) (hook
  `rt_hook_menu_buttons`).
* **Performance** (`fast_draw.cpp`): the game composes each frame in software.
  Its sprite draw (0x443540) copied the whole image on every frame for every
  mirrored, recoloured, faded or grey sprite, and recoloured each pixel through
  a linked list, which made large colour-cycling art (Rainbow Man, Comet Woman)
  very slow. The native version reads the original image directly and touches
  only visible pixels. The per-pixel alpha blitter, pixel read, collision scan
  and grid, memmove and memset are native too, with NEON on ARM. All give
  exactly the original results. Presenting reuses textures instead of
  making a new one per frame.
* **Console wording**: the title's "PRESS ENTER" (painted into Title-BG2.png)
  becomes "PRESS +" or "PRESS OPTIONS", the stage select's "PUSH [SELECT]"
  (StageSelectText.png) becomes "PUSH [-]" or "PUSH [TOUCH PAD]", the controller mapping screen's "PUSH
  [ESC] TO SKIP A FUNCTION" (ControlInfo.png) shows [-] [ZR] or [L1] [R1] key caps, and its prompts read
  "BUTTON FOR ..." instead of "PUSH KEY FOR ...". The art is replaced in the
  uploaded frame only where it matches exactly; the patterns are made at build
  time from the game's own images by `extract_font.py`.
* **Console options menu**: no MAP KEYBOARD INPUTS (no keyboard; its screen
  would wait forever). Its label objects are blanked and its item id zeroed
  before the menu is built, so the cursor skips the row (`rt_menu_tweaks`,
  `rt_hook_options_update`).
* **Cheats** (port menu): see "Port menu".
* **Loading bar** is drawn over the game's own loading splash.
* **Latency**: Switch waits for the GPU after each present (`glFinish`,
  `RECOMP_GLFINISH=0` disables) so at most one frame is queued.
* **Joystick mapping skip**: on the MAP CONTROLLER INPUTS screen (0x4fcf30,
  hooked), - and ZR (PlayStation: L1 and R1) within 3 frames skip the entry (the game's Escape); a lone
  press of either is delivered 3 frames late on that screen only, so it can still be
  mapped.
* **Loading**: 1 MiB stdio buffers for read-only files (the asset load is ~105k
  small reads; 25 s on Switch before); a progress bar (bytes read / size of
  `Assets/*.mmu`) is drawn while the initial load blocks frames.
* **NRO**: title "Mega Man Unlimited", author "MegaPhilX (port by
  mysterypaint)", icon extracted from MMU.exe at build time
  (the 1UP Mega Man head from gameobjects.mmu, `tools/recomp/extract_icon.py`,
  needs Pillow). The Switch software keyboard runs on a helper thread so the
  audio keeps playing while it is open.

## Port menu

`src/port_menu.cpp` (Dear ImGui, `mmu_imgui`). **L and X together** toggle it
(F1 on a keyboard); after the initial load, "L AND X FOR MENU" appears in the
game's own 8x8 font (`native_text.cpp`, font extracted at build time by
`tools/recomp/extract_font.py`) and fades out in 4 quantized steps. On Switch
the menu fills the screen with the tabs on the left (Shipwright / 2Ship2Harkinian
/ Starship style); on desktop it is a window over the game. Controls: ZL / ZR change
tabs (or touch / D-pad + A on the tab list), D-pad left / right also crosses
between the tab list and the page when nothing further is that way, A
(right) selects and B (bottom) goes back (`ConfigNavSwapGamepadButtons`), the
touch screen drives the pointer, and number fields open the Switch software
keyboard once per activation. On computers the mouse, the keyboard (arrows, Enter,
Q / E tabs, Esc closes) and any controller work; ImGui runs in window points there
(the renderer is scaled to HiDPI pixels), and its text size follows the window
height (`apply_scale`). ImGui gets input only while the menu is open: it queues
events until its next frame, so the game's input would otherwise replay in the
menu. While it is open the game gets no input (held
buttons are released on open). Quit Game asks for confirmation.

* **Settings**: every game option (the options object *[0x6c55d8]: +0 display,
  +4 music, +8 sfx, +0xc filtering, +0x10 down+jump slide, +0x14 analog
  dead zone, +0x18 vsync, +0x1c alternate music, +0x20 Omega weapons, +0x24
  short cutscenes), screen shader and colour filter (all of OpenHCL-Switch2's),
  and live shader tuning: the menu hides, a panel with every shader parameter
  stays over the game and hides after 0.5 s without input.
* **Audio**: master (port, ramped gain on the mixed output), music and sound
  effects (the game's values, 0-128, applied with the lifted Mix_VolumeMusic /
  Mix_Volume).
* **Cheats**: infinite health (hook 0x5b0130 cancels damage), lives / screws /
  E-Tanks / W-Tanks (kept from dropping in the live slot), weapon energy (hook
  on the setter 0x420eb0), Moon Jump (0x5af591, after Fall's gravity step, sets the
  jump speed against the gravity global 0x6c5598 while Jump is held, so gravity
  never builds up, off ladders and under ceilings too; release resets vy to 0;
  0x5af037 cuts a released jump to 0), fast knockback (Hurt 0x5acbf0 / HurtSlide
  0x5a8df0 get their timer +0x178 and push +0x60 zeroed so they end on their
  first update; HurtKnockback 0x5a9040 is skipped and switches straight to Hurt),
  always charged Mega Buster shots (skip hook on press-fire 0x61c510 fires a full
  charge through 0x61d280; release hook stops a second shot), jump height multiplier
  (0x5a9ef3 / 0x5af76c, after the jump velocity GameParam 0xccf2a219).
* **Save Editor**: the live slot (save manager *[0x6c55a4] + 0xc8) or any of
  SavedGame.slots: lives, screws, E-Tanks (0-4), small E-Tanks (0-3, carrying
  into E-Tanks), W-Tanks (0-4), Eddie, Beat, Spike Shields, Energy Balancer
  (on/off), YOKU letters, difficulty, story progress, play time, weapons
  acquired and (live) weapon energy and Mega Man's health (player +0x150,
  player from hook 0x5b02f0); plus SavedGame's global progress. Layouts come
  from the protobuf offset tables in MMU.exe (SavedGame 0x697230,
  SavedGameSlot 0x6972e0); edits set the field's has-bit so the game
  serializes them on its next save.

Settings live in `mmu_port.ini` (Switch: next to the logs; desktop: the game
folder): `shader=`, `filter=`, `master_volume=`, `shader_param=<mode> <name> <v>`.

Missing game files: `missing_game.cpp` shows which file is missing, where the
files go and MegaPhilX's official page; X (PlayStation: Circle) exits.

Audio during long work between frames (DISPLAY SIZE re-uploads every texture)
is kept fed from the GL shims (`pump_audio_soon`).

Debug: `RECOMP_MENU=<tab>` opens the menu at start (9: the shader panel),
`RECOMP_MENU_SLOT=<n>` selects a saved slot, `RECOMP_SCREENSHOT` also captures
the missing-files screen.
