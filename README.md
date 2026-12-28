# Mega Man Unlimited: native port

[Mega Man Unlimited](https://megaphilx.com/index.php/home/games/mega-man-unlimited/)
is a free Windows fan game by MegaPhilX. This port runs it on other systems
without an emulator. The original program is translated into code for each
platform, so it plays like the original.

**[Download the latest release](https://github.com/mysterypaintwo/MMURecomp/releases)**

**The game itself is not included.** You need your own copy of version 1.3.1,
free from [MegaPhilX's page](https://megaphilx.com/index.php/home/games/mega-man-unlimited/).
The `README.txt` in each download explains where to put it, the controls and
the port's own menu.

## Platforms

- Nintendo Switch and Switch 2 (homebrew)
- PlayStation 4 and PlayStation 5 (homebrew; new, and not yet tried on a real console)
- macOS 11 or later (Apple Silicon and Intel)
- Linux (64-bit x86)
- Windows 10 or later (64-bit)

The port adds larger screen sizes and a menu (**F1**, or **L + X** on a
controller; **L1 + Triangle** on PlayStation) with volume, cheats and a save editor. The Switch versions also
have screen filters.

## Building

### 1. Add the game

Copy everything from inside your Mega Man Unlimited folder into [`game/`](game/README.md),
so that `game/MMU.exe` exists. Git ignores these files.

### 2. Install the tools

You need Python 3.9+, CMake 3.24+, a C++ compiler and about 8 GB of memory:

| Your computer | Command |
|---|---|
| macOS | `xcode-select --install`, then `brew install cmake ninja` |
| Debian 12+ / Ubuntu 24.04+ | `sudo apt install git make cmake ninja-build g++ python3-venv libsdl2-dev` |
| Windows | Use [WSL](https://learn.microsoft.com/windows/wsl/install) with Ubuntu, then the line above |

The build downloads everything else it needs.

### 3. Build and play

```sh
make run
```

`make` alone only builds. The program is `build/native/mmu_recomp`.

## Building for other platforms

| Command | Result | Also needs |
|---|---|---|
| `make macos` | `build/macos/mmu_recomp` | a Mac |
| `make linux` | `build/linux/mmu_recomp` | [Docker](https://docs.docker.com/get-docker/), running |
| `make windows` | `build/windows/mmu_recomp.exe` | MinGW-w64: `brew install mingw-w64` or `sudo apt install g++-mingw-w64-x86-64-posix` |
| `make switch` | `build/switch/mmu_recomp.nro` | [devkitPro](https://devkitpro.org/wiki/Getting_Started): `dkp-pacman -S switch-dev switch-sdl2 switch-mesa` |
| `make switch2` | `build/switch2/mmu_recomp.nro` | devkitPro with `switch-sdl2`, libounce and OunceVK |
| `make ps4` | `build/ps4/mmu_recomp.pkg` | a Mac or Linux with LLVM: `brew install llvm lld` or `sudo apt install clang-18 lld-18 llvm-18` |
| `make ps5` | `build/ps5/eboot.elf` | the same as for PS4 |
| `make all` | all of the above | skips what your computer has no tools for |
| `make dist` | all of the above, as archives in `dist/` | |

`make clean` deletes `build/`. Without `make`, use the script behind these
commands: `python3 tools/build.py --help`.

**Please do not commit the `game/` or `build/` folders.** Both contain the
original game or code made from it.

## What is where

| Folder | Contents |
|---|---|
| `src/` | the port: screen, sound, controls, menu and speed improvements |
| `tools/` | the build script and the translator |
| `game/` | your copy of the original game |
| `packaging/` | the players' readme and other files for releases |
| `third_party/` | Dear ImGui, for the port's menu; dlmalloc, for PS4 memory |
| `reconstruction/` | an earlier, unfinished rewrite, kept for its notes about the game |

How it all works, with debugging and testing tools: [docs/TECHNICAL.md](docs/TECHNICAL.md).

## Credits and license

Mega Man Unlimited is by MegaPhilX and team. Mega Man is a trademark of Capcom.
This free, unofficial port is not affiliated with or endorsed by either.

The port's own code is under the license in [LICENSE](LICENSE). It uses
[SDL 2](https://libsdl.org) (zlib), [Dear ImGui](https://github.com/ocornut/imgui)
(MIT) and [perfect-retroshaders](src/shaders/LICENSE-perfect-retroshaders.txt) (MIT).
The PlayStation builds also use [OpenOrbis](https://github.com/OpenOrbis/OpenOrbis-PS4-Toolchain)
(GPL 3), [ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk) (GPL 3 or later)
and [dlmalloc](third_party/dlmalloc/LICENSE.txt) (MIT-0).
