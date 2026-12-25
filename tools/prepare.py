#!/usr/bin/env python3
# Build the recompiler tools and generate the ROM, symbols and RSP code under build/. The game's code is generated from
# them by the build, see tools/cmake/game_code.cmake.
import argparse
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TOOLS = ROOT / "build/tools"
GEN = ROOT / "build/gen"
CONFIG = ROOT / "tools/recomp"
EXE = ".exe" if os.name == "nt" else ""


def run(*cmd):
    print("+ " + " ".join(str(c) for c in cmd))
    subprocess.run([str(c) for c in cmd], check=True, cwd=ROOT)


def apply_patches():
    # small changes on top of the pinned submodules, skipped if already applied
    for patch, repo in [("n64modernruntime.patch", "lib/N64ModernRuntime"), ("n64recomp.patch", "lib/N64ModernRuntime/N64Recomp"),
                        ("rt64.patch", "lib/rt64")]:
        path = ROOT / "tools/patches" / patch
        check = subprocess.run(["git", "-C", ROOT / repo, "apply", "--reverse", "--check", path], capture_output=True)
        if check.returncode != 0:
            run("git", "-C", ROOT / repo, "apply", path)


def build_tools():
    # the fmt and rabbitizer versions pinned by N64Recomp need a nudge on newer compilers. Setting the
    # flags replaces CMake's defaults, so on Windows they're repeated, /EHsc above all.
    if not (TOOLS / "build.ninja").exists():
        run("cmake", "-S", ROOT / "lib/N64ModernRuntime/N64Recomp", "-B", TOOLS, "-G", "Ninja",
            "-DCMAKE_BUILD_TYPE=Release",
            f"-DCMAKE_PROJECT_FMT_INCLUDE={ROOT / 'tools/cmake/fmt_std.cmake'}",
            "-DCMAKE_CXX_FLAGS=" + ("/DWIN32 /D_WINDOWS /EHsc /FIcstdlib" if os.name == "nt" else "-include cstdlib"))
    # always built, so a change to the patches above reaches the tools. N64Recomp is the library,
    # the N64Recomp program is N64RecompCLI
    run("cmake", "--build", TOOLS, "--target", "N64RecompCLI", "RSPRecomp")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("base", help="oot ntsc 1.0 rom (z64, v64 or n64)")
    args = parser.parse_args()

    py = sys.executable
    GEN.mkdir(parents=True, exist_ok=True)

    apply_patches()
    build_tools()

    run(py, "tools/romtool.py", "patch", args.base, ROOT / "assets/tml.bps",
        "-o", GEN / "tml.z64", "--drop-models", GEN / "item_drop_models.h")
    run(py, "tools/romtool.py", "decompress", GEN / "tml.z64", "-o", GEN / "tml_decompressed.z64")
    run(py, "tools/gen_syms.py", GEN / "tml_decompressed.z64",
        "-o", GEN / "tml.syms.toml", "--data-output", GEN / "tml.datasyms.toml")

    run(TOOLS / f"RSPRecomp{EXE}", CONFIG / "aspMain.toml")
    run(TOOLS / f"RSPRecomp{EXE}", CONFIG / "njpgdspMain.toml")

    print("\ndone, now build with cmake, see BUILDING.md")


if __name__ == "__main__":
    main()
