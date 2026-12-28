#!/usr/bin/env python3
"""Build Mega Man Unlimited for one or more platforms.

    python3 tools/build.py                    # for this computer
    python3 tools/build.py macos windows      # these platforms
    python3 tools/build.py all --package      # everything, with archives to share

Platforms and what they need, besides Python 3.9+, CMake 3.24+ and a C++ compiler:

    native     this computer (on Linux also the package libsdl2-dev)
    macos      Apple Silicon and Intel in one program; only on a Mac
    linux      64-bit x86; needs Docker
    windows    64-bit x86; needs MinGW-w64
    switch     needs devkitPro with switch-dev, switch-sdl2 and switch-mesa
    switch2    needs devkitPro with switch-sdl2, libounce and OunceVK
    ps4, ps5   need Clang and LLD 18 or later; only on macOS and Linux

"all" is every platform except native, and skips those this computer has no
tools for. The programs go to build/<platform>/ and the archives to dist/. The
original game is read from game/ (or --game) and is never put in an archive.
"""

from __future__ import annotations

import argparse
import hashlib
import os
from pathlib import Path
import platform
import re
import shutil
import subprocess
import sys
import tarfile
import urllib.request
import zipfile

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build"
DIST = ROOT / "dist"
DEPS = BUILD / "deps"
REQUIREMENTS = ROOT / "tools" / "recomp" / "requirements.txt"
DEVKITPRO = Path(os.environ.get("DEVKITPRO") or "/opt/devkitpro")

SDL = "SDL2-2.32.10"
SDL_URL = f"https://github.com/libsdl-org/SDL/releases/download/release-2.32.10/{SDL}.tar.gz"
SDL_SHA256 = "5f5993c530f084535c65a6879e9b26ad441169b3e25d789d83287040a9ca5165"

# PS4 and PS5: SDL2's PS5 version at a fixed commit, with a patch that adds PS4.
PLAYSTATION_SDL_URL = "https://github.com/ps5-payload-dev/SDL"
PLAYSTATION_SDL_COMMIT = "ee4c47dc0d617b3bc8f35108f9956baf228a1322"
PLAYSTATION_SDL_PATCH = ROOT / "cmake" / "playstation-sdl.patch"
PLAYSTATION_SDKS = {  # archive, SHA-256, the SDK's folder inside
    "ps4": ("https://github.com/OpenOrbis/OpenOrbis-PS4-Toolchain/releases/download/v0.5.4/toolchain-llvm-18.tar.gz",
            "3c7cd5bb593ca74fa1c13fd59f3938dc0fc07985167f7275063019e63abe4526", "OpenOrbis/PS4Toolchain"),
    "ps5": ("https://github.com/ps5-payload-dev/sdk/releases/download/v0.50/ps5-payload-sdk.zip",
            "2993a69e52fea04a32bf1753318fc60b3f918ab635bdf946870e7d1849557bb2", "ps5-payload-sdk"),
}
LLVM_VERSION = 18  # the oldest that works
LLVM_TOOLS = ("clang", "clang++", "ld.lld", "llvm-config", "llvm-ar", "llvm-ranlib", "llvm-nm", "llvm-objcopy",
              "llvm-objdump", "llvm-readelf", "llvm-strip")

# The program that each platform's build makes.
PROGRAMS = {
    "native": "mmu_recomp.exe" if os.name == "nt" else "mmu_recomp",
    "macos": "mmu_recomp",
    "linux": "mmu_recomp",
    "windows": "mmu_recomp.exe",
    "switch": "mmu_recomp.nro",
    "switch2": "mmu_recomp.nro",
    "ps4": "mmu_recomp.pkg",
    "ps5": "eboot.elf",
}
ARCHIVES = {"macos": "macos.zip", "linux": "linux-x86_64.tar.gz", "windows": "windows-x64.zip",
            "switch": "switch.zip", "switch2": "switch2.zip", "ps4": "ps4.zip", "ps5": "ps5.zip"}
CONSOLES = {
    "switch": ("libnx/switch.specs", "portlibs/switch/lib/libSDL2.a", "portlibs/switch/lib/libEGL.a"),
    "switch2": ("libounce/switch.specs", "portlibs/switch/lib/libSDL2.a", "portlibs/switch2/lib/libEGL.a"),
}
TOOLCHAINS = {"linux": "LinuxAmd64", "windows": "MinGW64", "switch": "Switch1", "switch2": "Switch2",
              "ps4": "PS4", "ps5": "PS5"}
DOCKER_IMAGE = "mmu-recomp-linux"
LINUX_GLIBC = (2, 31)  # promised in packaging/README.txt; set by packaging/linux.Dockerfile

GAME_FILES = [
    "MMU.exe", "msvcr90.dll", "msvcp90.dll", "SDL.dll", "SDL_gfx.dll", "SDL_image.dll", "SDL_mixer.dll",
    "libogg-0.dll", "libvorbis-0.dll", "libvorbisfile-3.dll", "libpng15-15.dll", "ogg.dll", "vorbis.dll",
    "vorbisfile.dll", *(f"Assets/{name}.mmu" for name in (
        "cutscenedefs", "cutscenes", "gameobjects", "guns", "levelart", "levels", "menus", "misc"))]
GAME_NOTE = """Copy everything from inside your own Mega Man Unlimited folder here, so that
MMU.exe is directly in this folder. README.txt explains where to get the game.
"""


class BuildError(Exception):
    pass


def run(*command, **options) -> None:
    command = [str(part) for part in command]
    print("$", " ".join(command), flush=True)
    if subprocess.run(command, **options).returncode != 0:
        raise BuildError(f"{Path(command[0]).name} failed; its messages are above.")


def find_llvm() -> dict[str, Path]:
    """The LLVM programs, from one or more folders: Homebrew keeps LLD apart from Clang."""
    folders = []
    for pattern in ("/opt/homebrew/opt/{}*/bin", "/usr/local/opt/{}*/bin", "/usr/lib/{}-*/bin"):
        for name in ("llvm", "lld"):
            root, _, rest = pattern.format(name).partition("*")
            parent = Path(root).parent
            found = [path / "bin" for path in parent.glob(Path(root).name + "*")] if parent.is_dir() else []
            # Newest first; Homebrew's folder without a number is the newest.
            folders += sorted(found, key=lambda path: [int(n) for n in re.findall(r"\d+", path.parent.name)] or [999],
                              reverse=True)
    folders += [Path(name) for name in os.environ.get("PATH", "").split(os.pathsep) if name]
    if os.environ.get("MMU_LLVM"):
        folders.insert(0, Path(os.environ["MMU_LLVM"]))
    tools: dict[str, Path] = {}
    for folder in folders:
        # Clang and its tools must be of one version. Apple's Clang has no llvm-config.
        if "clang" not in tools and all((folder / name).exists() for name in LLVM_TOOLS if name != "ld.lld"):
            version = subprocess.run([folder / "llvm-config", "--version"], capture_output=True, text=True).stdout
            if re.match(r"\d+", version) and int(version.split(".")[0]) >= LLVM_VERSION:
                tools |= {name: folder / name for name in LLVM_TOOLS if name != "ld.lld"}
        if "ld.lld" not in tools and (folder / "ld.lld").exists():
            version = subprocess.run([folder / "ld.lld", "--version"], capture_output=True, text=True).stdout
            if (match := re.search(r"LLD (\d+)", version)) and int(match.group(1)) >= LLVM_VERSION:
                tools["ld.lld"] = folder / "ld.lld"
    return tools


def missing_tools(target: str) -> str | None:
    """What this computer lacks to build a platform, or None."""
    if target == "native":
        return None
    if target == "macos":
        return None if sys.platform == "darwin" else "a Mac"
    if target == "linux":
        if not shutil.which("docker"):
            return "Docker"
        running = subprocess.run(["docker", "info"], capture_output=True).returncode == 0
        return None if running else "Docker to be running"
    if target == "windows":
        return None if shutil.which("x86_64-w64-mingw32-g++") else "MinGW-w64 (x86_64-w64-mingw32-g++)"
    if target in PLAYSTATION_SDKS:
        if os.name == "nt":
            return "macOS or Linux (on Windows: WSL)"
        if not shutil.which("git"):
            return "Git"
        tools = find_llvm()
        missing = [name for name in ("clang", "ld.lld") if name not in tools]
        return f"{' and '.join(missing)} from LLVM {LLVM_VERSION} or later" if missing else None
    needed = ("devkitA64/bin/aarch64-none-elf-g++", "tools/bin/elf2nro", "tools/bin/nacptool", *CONSOLES[target])
    missing = [name for name in needed if not (DEVKITPRO / name).exists()]
    return f"{', '.join(missing)} in {DEVKITPRO}" if missing else None


def check_game(game: Path) -> None:
    missing = [name for name in GAME_FILES if not (game / name).exists()]
    if missing:
        raise BuildError(f"The original game is not complete in {game}.\nMissing: {', '.join(missing)}\n"
                         "Copy the contents of your Mega Man Unlimited folder there; see game/README.md.")


def find_python() -> Path:
    """A Python with the packages of requirements.txt: this one, or one made in build/python."""
    check = "import capstone, google.protobuf, PIL"
    folder = BUILD / "python"
    own = folder / ("Scripts/python.exe" if os.name == "nt" else "bin/python3")
    for python in (Path(sys.executable), own):
        if python.exists() and subprocess.run([python, "-c", check], capture_output=True).returncode == 0:
            return python
    run(sys.executable, "-m", "venv", folder)
    run(own, "-m", "pip", "install", "--quiet", "-r", REQUIREMENTS)
    return own


def translate(game: Path) -> None:
    """Translate MMU.exe and its DLLs to C in build/gen, unless that is up to date."""
    recomp = ROOT / "tools" / "recomp"
    inputs = [recomp / "lift.py", recomp / "function_inventory.txt", *recomp.glob("extra_entries.txt"),
              *sorted(path for path in game.iterdir() if path.suffix.lower() in (".exe", ".dll"))]
    digest = hashlib.sha256()
    for path in inputs:
        digest.update(path.name.encode() + hashlib.sha256(path.read_bytes()).digest())
    folder = BUILD / "gen"
    stamp = folder / "inputs.sha256"
    if stamp.exists() and stamp.read_text() == digest.hexdigest():
        return
    print("Translating the game to C (about a minute)", flush=True)
    shutil.rmtree(folder, ignore_errors=True)
    run(find_python(), recomp / "lift.py", game / "MMU.exe", folder, "--files", "48")
    stamp.write_text(digest.hexdigest())


def download(url: str, sha256: str, folder: str, destination: Path) -> Path:
    """Download an archive, check it and move the folder inside it to `destination`."""
    if destination.exists():
        return destination
    DEPS.mkdir(parents=True, exist_ok=True)
    archive = DEPS / url.rsplit("/", 1)[1]
    if not archive.exists() or hashlib.sha256(archive.read_bytes()).hexdigest() != sha256:
        print(f"Downloading {url}", flush=True)
        if shutil.which("curl"):
            run("curl", "-fsSL", "-o", archive, url)
        else:
            urllib.request.urlretrieve(url, archive)
    if hashlib.sha256(archive.read_bytes()).hexdigest() != sha256:
        archive.unlink()
        raise BuildError(f"The download of {archive.name} is damaged. Try again.")
    # Unpack beside it first, so that an interrupted run leaves no half folder.
    partial = DEPS / "unpack"
    shutil.rmtree(partial, ignore_errors=True)
    if archive.suffix == ".zip":
        with zipfile.ZipFile(archive) as pack:
            for info in pack.infolist():
                path = Path(pack.extract(info, partial))
                if mode := (info.external_attr >> 16) & 0o777:  # zipfile forgets which files are programs
                    path.chmod(mode | 0o600)
    else:
        with tarfile.open(archive) as tar:
            tar.extractall(partial, **({"filter": "data"} if hasattr(tarfile, "data_filter") else {}))
    (partial / folder).rename(destination)
    shutil.rmtree(partial)
    archive.unlink()
    return destination


def sdl_source() -> Path:
    return download(SDL_URL, SDL_SHA256, SDL, DEPS / SDL)


def playstation_sdl_source() -> Path:
    # A new patch means a new folder, and so a new build of SDL2.
    patch = hashlib.sha256(PLAYSTATION_SDL_PATCH.read_bytes()).hexdigest()[:8]
    source = DEPS / f"SDL2-playstation-{patch}"
    if source.exists():
        return source
    partial = DEPS / "unpack-sdl"
    shutil.rmtree(partial, ignore_errors=True)
    partial.mkdir(parents=True)
    git = ["git", "-C", partial, "-c", "core.autocrlf=false"]
    run(*git, "init", "-q")
    # Git checks what it gets against the commit id.
    run(*git, "fetch", "-q", "--depth", "1", PLAYSTATION_SDL_URL, PLAYSTATION_SDL_COMMIT)
    run(*git, "checkout", "-q", PLAYSTATION_SDL_COMMIT)
    run(*git, "apply", PLAYSTATION_SDL_PATCH)
    shutil.rmtree(partial / ".git")
    partial.rename(source)
    return source


def playstation_environment(target: str) -> dict[str, str]:
    """Get the console's SDK, and put the LLVM programs in one folder, as the SDKs expect."""
    sdk = download(*PLAYSTATION_SDKS[target], DEPS / f"sdk-{target}")
    tools = find_llvm()
    folder = DEPS / "llvm"
    folder.mkdir(exist_ok=True)
    for name, path in tools.items():
        link = folder / name
        if name != "llvm-config" and not (link.is_symlink() and link.readlink() == path):
            link.unlink(missing_ok=True)
            link.symlink_to(path)
    config = folder / "llvm-config"
    config.write_text(f"#!/bin/sh\n[ \"$1\" = --bindir ] && echo '{folder}' && exit\n"
                      f"exec '{tools['llvm-config']}' \"$@\"\n")
    config.chmod(0o755)
    return {"MMU_LLVM_BIN": str(folder), "LLVM_CONFIG": str(config),
            "OO_PS4_TOOLCHAIN" if target == "ps4" else "PS5_PAYLOAD_SDK": str(sdk)}


def cmake_commands(target: str, root, game, python, sdl, sdl_install, build, sdl_build) -> list[list]:
    """The CMake steps for one platform. Paths are arguments because Docker sees other ones."""
    common = ["-DCMAKE_BUILD_TYPE=Release"]
    if target == "linux" or shutil.which("ninja"):
        common += ["-G", "Ninja"]
    elif os.name == "nt":
        common += ["-G", "MinGW Makefiles"]
    if target in TOOLCHAINS:
        common.append(f"-DCMAKE_TOOLCHAIN_FILE={root}/cmake/{TOOLCHAINS[target]}Toolchain.cmake")
    if target in ("native", "macos") and sys.platform == "darwin":
        common.append("-DCMAKE_OSX_DEPLOYMENT_TARGET=11.0")
        if target == "macos":
            common.append("-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64")
    jobs = ["--parallel", os.environ.get("CMAKE_BUILD_PARALLEL_LEVEL") or str(os.cpu_count() or 4)]
    steps = []
    if sdl:
        # A static SDL2, so that the program is a single file.
        steps += [["cmake", "-S", sdl, "-B", sdl_build, *common, "-DSDL_SHARED=OFF", "-DSDL_STATIC=ON",
                   "-DSDL_STATIC_PIC=ON", "-DSDL_TEST=OFF", f"-DCMAKE_INSTALL_PREFIX={sdl_install}"],
                  ["cmake", "--build", sdl_build, *jobs],
                  ["cmake", "--install", sdl_build]]
    game_options = [f"-DMMU_GAME_DIR={game}", f"-DMMU_PYTHON={python}"]
    if sdl_install:
        game_options.append(f"-DSDL2_DIR={sdl_install}/lib/cmake/SDL2")
    steps += [["cmake", "-S", root, "-B", build, *common, *game_options], ["cmake", "--build", build, *jobs]]
    return steps


def build_target(target: str, game: Path) -> Path:
    build = BUILD / target
    # Consoles use devkitPro's SDL2; a native Linux build uses the installed one.
    bundled = target not in CONSOLES and not (target == "native" and sys.platform.startswith("linux"))
    if target in PLAYSTATION_SDKS:
        source = playstation_sdl_source()
        installed = DEPS / f"sdl-{target}-{source.name.rsplit('-', 1)[1]}"
    else:
        source = sdl_source() if bundled else None
        installed = DEPS / f"sdl-{target}"
    build_sdl = bundled and not (installed / "lib" / "cmake" / "SDL2").exists()

    if target == "linux":
        run("docker", "build", "-q", "-t", DOCKER_IMAGE, "-f", ROOT / "packaging" / "linux.Dockerfile",
            ROOT / "packaging")
        steps = cmake_commands(target, "/src", "/game", "/opt/py/bin/python3",
                               f"/src/build/deps/{SDL}" if build_sdl else None, f"/src/build/deps/{installed.name}",
                               f"/src/build/{target}", "/tmp/sdl")
        user = ["--user", f"{os.getuid()}:{os.getgid()}"] if sys.platform.startswith("linux") else []
        script = "\n".join(" ".join(f"'{part}'" for part in step) for step in steps)
        run("docker", "run", "--rm", *user, "-v", f"{ROOT}:/src", "-v", f"{game}:/game:ro",
            DOCKER_IMAGE, "sh", "-euxc", script)
    else:
        env = {**os.environ, "DEVKITPRO": str(DEVKITPRO)}
        if target in PLAYSTATION_SDKS:
            env |= playstation_environment(target)
        for step in cmake_commands(target, ROOT, game, find_python(), source if build_sdl else None,
                                   installed if bundled else None, build, DEPS / f"build-{target}"):
            run(*step, env=env)
        shutil.rmtree(DEPS / f"build-{target}", ignore_errors=True)
    return build / PROGRAMS[target]


def strip_program(target: str, program: Path) -> None:
    if target == "macos":
        run("strip", "-x", program)
        run("codesign", "--force", "--sign", "-", program)
    elif target == "windows":
        run("x86_64-w64-mingw32-strip", program)
    elif target == "linux":
        docker = ["docker", "run", "--rm", "-v", f"{program.parent}:/work", DOCKER_IMAGE]
        run(*docker, "x86_64-linux-gnu-strip", f"/work/{program.name}")
        symbols = subprocess.run([*docker, "x86_64-linux-gnu-readelf", "-V", f"/work/{program.name}"],
                                 capture_output=True, text=True, check=True).stdout
        newest = max(tuple(map(int, version.split("."))) for version in re.findall(r"GLIBC_([\d.]+)", symbols))
        if newest > LINUX_GLIBC:
            raise BuildError(f"The Linux program needs glibc {'.'.join(map(str, newest))}, newer than promised.")


def license_files(target: str) -> dict[str, Path]:
    files = {"mmu_recomp-LICENSE.txt": ROOT / "LICENSE",
             "DearImGui-LICENSE.txt": ROOT / "third_party" / "imgui" / "LICENSE.txt",
             "perfect-retroshaders-LICENSE.txt": ROOT / "src" / "shaders" / "LICENSE-perfect-retroshaders.txt"}
    if target in CONSOLES:
        files["SDL2-LICENSE.txt"] = DEVKITPRO / "portlibs/switch/licenses/switch-sdl2/LICENSE.txt"
        folders = [ROOT / "packaging" / "licenses" / "switch"]
        if target == "switch2":
            folders = [DEVKITPRO / "libounce/licenses", DEVKITPRO / "portlibs/switch2/share/licenses/ouncevk"]
        for folder in folders:
            files |= {path.name: path for path in folder.iterdir() if path.suffix in (".txt", ".rst")}
    if target in PLAYSTATION_SDKS:
        files["SDL2-LICENSE.txt"] = playstation_sdl_source() / "LICENSE.txt"
        files |= {path.name: path for path in (ROOT / "packaging" / "licenses" / target).iterdir()}
    if target == "ps4":
        files["dlmalloc-LICENSE.txt"] = ROOT / "third_party" / "dlmalloc" / "LICENSE.txt"
    if not files.get("SDL2-LICENSE.txt", Path("none")).exists():
        files["SDL2-LICENSE.txt"] = sdl_source() / "LICENSE.txt"
    return files


def package(target: str, program: Path) -> Path:
    """An archive with the program, the player's readme, licences and an empty game folder."""
    version = re.search(r"project\(mmu_recomp VERSION ([\d.]+)", (ROOT / "CMakeLists.txt").read_text()).group(1)
    name = f"mmu_recomp-v{version}-{ARCHIVES[target]}"
    stage = BUILD / "package" / target
    shutil.rmtree(stage, ignore_errors=True)
    # Console archives are unpacked to the root of the SD card.
    top = stage if target in CONSOLES else stage / "MegaManUnlimited"
    folder = top / "switch" / "mmu_recomp" if target in CONSOLES else top
    if target == "ps4":
        folder = stage / "mmu_recomp"  # goes to /data or a USB drive; the package is installed
    (folder / "game").mkdir(parents=True)
    (folder / "game" / "PUT GAME FILES HERE.txt").write_text(GAME_NOTE)
    shutil.copy2(program, folder / program.name)
    strip_program(target, folder / program.name)
    if target == "ps5":
        (folder / "sce_sys").mkdir()
        shutil.copyfile(program.parent / "icon0.png", folder / "sce_sys" / "icon0.png")
        shutil.copyfile(ROOT / "packaging" / "ps5" / "homebrew.js", folder / "homebrew.js")
    shutil.copyfile(ROOT / "packaging" / "README.txt", folder / "README.txt")
    (folder / "licenses").mkdir()
    for license_name, source in license_files(target).items():
        shutil.copyfile(source, folder / "licenses" / license_name)

    DIST.mkdir(exist_ok=True)
    archive = DIST / name
    files = sorted(path for path in stage.rglob("*") if path.is_file())
    if name.endswith(".tar.gz"):
        def anonymous(info: tarfile.TarInfo) -> tarfile.TarInfo:
            info.uid = info.gid = 0
            info.uname = info.gname = ""
            return info
        with tarfile.open(archive, "w:gz") as tar:
            for path in files:
                tar.add(path, path.relative_to(stage), filter=anonymous)
    else:
        with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as pack:
            for path in files:
                pack.write(path, path.relative_to(stage))
    shutil.rmtree(stage)
    return archive


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("targets", nargs="*", metavar="platform", help=f"{', '.join(PROGRAMS)} or all")
    parser.add_argument("--package", action="store_true", help="also write an archive to dist/")
    parser.add_argument("--game", type=Path, default=ROOT / "game", help="the original game (default: game/)")
    args = parser.parse_args()
    asked = args.targets or ["native"]
    if unknown := set(asked) - {*PROGRAMS, "all"}:
        parser.error(f"unknown platform: {', '.join(sorted(unknown))}")
    if args.package and asked == ["native"]:
        parser.error("--package needs a platform, for example: macos --package")
    targets = [name for name in PROGRAMS if name in asked or ("all" in asked and name != "native")]

    try:
        if not shutil.which("cmake"):
            raise BuildError(f"CMake is not installed ({platform.system()}: see README.md).")
        game = args.game.resolve()
        check_game(game)
        for target in list(targets):
            if missing := missing_tools(target):
                if target in asked:
                    raise BuildError(f"The {target} build needs {missing}. See README.md.")
                print(f"Skipping {target}: it needs {missing}.", flush=True)
                targets.remove(target)
        translate(game)
        results = []
        for target in targets:
            print(f"\n=== {target}", flush=True)
            program = build_target(target, game)
            results.append(program)
            if args.package and target != "native":
                results.append(package(target, program))
    except (BuildError, OSError, subprocess.CalledProcessError) as error:
        print(f"\nbuild.py: {error}", file=sys.stderr)
        return 1
    print("\nDone:")
    for path in results:
        print(f"  {path.relative_to(ROOT)} ({path.stat().st_size / 1e6:.1f} MB)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
