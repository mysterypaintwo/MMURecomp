#!/usr/bin/env python3
"""Pack the PS4 program into an installable .pkg with the OpenOrbis SDK's tools.

    ps4_package.py <program.elf> <icon0.png> <out.pkg> --version 1.1

Needs OO_PS4_TOOLCHAIN and MMU_LLVM_BIN, which tools/build.py sets. Called by
CMakeLists.txt.
"""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

TITLE = "Mega Man Unlimited"
TITLE_ID = "MMUR00001"
CONTENT_ID = f"IV0000-{TITLE_ID}_00-MEGAMANUNLIMITED"
SDK = Path(os.environ["OO_PS4_TOOLCHAIN"])
MAC = sys.platform == "darwin"
TOOLS = SDK / "bin" / ("macos" if MAC else "linux")
# PkgTool is a .NET program: this makes it independent of the system's ICU.
ENVIRONMENT = {**os.environ, "DOTNET_SYSTEM_GLOBALIZATION_INVARIANT": "1"}


def run(*command, folder):
    result = subprocess.run([str(part) for part in command], cwd=folder, env=ENVIRONMENT, text=True,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if result.returncode != 0:
        sys.exit(f"{Path(command[0]).name} failed:\n{result.stdout}")
    return result.stdout


def check_segments(program, folder):
    """create-fself sometimes writes the data segment twice; the console then
    refuses to start the app (CE-41839-5)."""
    headers = run(Path(os.environ["MMU_LLVM_BIN"]) / "llvm-readelf", "-lW", program, folder=folder)
    writable = [line for line in headers.splitlines() if line.split()[:1] == ["LOAD"] and " RW " in line]
    if len(writable) != 1:
        sys.exit(f"The converted program has {len(writable)} writable segments instead of 1:\n{headers}")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("program", type=Path)
    parser.add_argument("icon", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--version", required=True)
    args = parser.parse_args()
    major, minor = (args.version.split(".") + ["0"])[:2]
    version = f"{int(major):02}.{minor.ljust(2, '0')[:2]}"  # 1.1 is 01.10

    with tempfile.TemporaryDirectory(prefix="mmu-pkg-", dir=args.output.resolve().parent) as temp:
        stage = Path(temp)
        (stage / "sce_sys").mkdir()
        (stage / "sce_module").mkdir()
        shutil.copyfile(args.icon, stage / "sce_sys" / "icon0.png")
        for module in ("libc.prx", "libSceFios2.prx"):  # OpenOrbis' own replacements
            shutil.copyfile(SDK / "samples" / "hello_world" / "sce_module" / module, stage / "sce_module" / module)

        run(TOOLS / ("create-fself-macos" if MAC else "create-fself"), f"-in={args.program.resolve()}",
            "-out=program.oelf", "--eboot", "eboot.bin", "--paid", "0x3800000000000011", folder=stage)
        check_segments("program.oelf", stage)

        pkgtool = TOOLS / "PkgTool.Core"
        sfo = "sce_sys/param.sfo"
        run(pkgtool, "sfo_new", sfo, folder=stage)
        for name, kind, size, value in (
                ("APP_TYPE", "Integer", 4, 1), ("APP_VER", "Utf8", 8, version), ("ATTRIBUTE", "Integer", 4, 0),
                ("CATEGORY", "Utf8", 4, "gd"), ("CONTENT_ID", "Utf8", 48, CONTENT_ID),
                ("DOWNLOAD_DATA_SIZE", "Integer", 4, 0), ("SYSTEM_VER", "Integer", 4, 0),
                ("TITLE", "Utf8", 128, TITLE), ("TITLE_ID", "Utf8", 12, TITLE_ID), ("VERSION", "Utf8", 8, version)):
            run(pkgtool, "sfo_setentry", sfo, name, "--type", kind, "--maxsize", size, "--value", value, folder=stage)

        files = ["eboot.bin", sfo, "sce_sys/icon0.png", "sce_module/libc.prx", "sce_module/libSceFios2.prx"]
        run(TOOLS / "create-gp4", "-out", "pkg.gp4", f"--content-id={CONTENT_ID}", "--files", " ".join(files),
            folder=stage)
        (stage / "out").mkdir()
        messages = run(pkgtool, "pkg_build", "pkg.gp4", "out", folder=stage)
        package = stage / "out" / f"{CONTENT_ID}.pkg"
        if not package.exists():
            sys.exit(f"PkgTool made no package:\n{messages}")
        checks = run(pkgtool, "pkg_validate", package, folder=stage)
        if "ERROR" in checks.upper() or "FAIL" in checks.upper():
            sys.exit(f"The package is not valid:\n{checks}")
        package.replace(args.output)


if __name__ == "__main__":
    main()
