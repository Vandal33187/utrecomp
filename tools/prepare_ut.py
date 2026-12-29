#!/usr/bin/env python3
# Ultimate Trial: build the recompiler tools and generate the ROM, symbols, game code and RSP code under build/gen/.
import argparse
import shutil
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import prepare
import romtool

UT_SHA1 = "fbf45bc39403272f697f0dbc5634e4b88994d1f0"  # ultimate_trial_v1.2.3_n64.bps on oot ntsc 1.0
UT_DMADATA_ROM = 0x111F0


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("rom", help="oot ntsc 1.0 rom together with the patch, or an already patched 1.2.3 rom")
    parser.add_argument("bps", nargs="?", help="ultimate_trial_v1.2.3_n64.bps")
    args = parser.parse_args()

    rom = romtool.load(args.rom)
    if args.bps is not None:
        if romtool.sha1(rom) != romtool.BASE_SHA1:
            sys.exit(f"{args.rom} is not an ntsc 1.0 rom (sha1 {romtool.sha1(rom)})")
        rom = romtool.apply_bps(rom, Path(args.bps).read_bytes())
    if romtool.sha1(rom) != UT_SHA1:
        sys.exit(f"this is not Ultimate Trial 1.2.3 (sha1 {romtool.sha1(rom)}, expected {UT_SHA1})")

    gen = prepare.GEN
    gen.mkdir(parents=True, exist_ok=True)
    (gen / "ut.z64").write_bytes(rom)
    romtool.DMADATA_ROM = UT_DMADATA_ROM
    (gen / "ut_decompressed.z64").write_bytes(romtool.decompress(rom))

    # the mod Seam Hunter, only for looks
    try:
        prepare.run(sys.executable, "tools/seam_hunter.py", gen / "ut_decompressed.z64")
    except (SystemExit, Exception):
        print("the mod Seam Hunter is left out, making it needs numpy, pillow and xxhash")

    prepare.apply_patches()
    prepare.build_tools()
    prepare.run(sys.executable, "tools/gen_syms_ut.py", gen / "ut_decompressed.z64", "-o", gen / "ut.syms.toml")

    # stale files would be compiled along with the new ones
    shutil.rmtree(gen / "game", ignore_errors=True)
    (gen / "game").mkdir()
    (gen / "rsp").mkdir(exist_ok=True)
    prepare.run(prepare.TOOLS / f"N64Recomp{prepare.EXE}", prepare.CONFIG / "ut.toml")
    prepare.run(prepare.TOOLS / f"RSPRecomp{prepare.EXE}", prepare.CONFIG / "ut_aspMain.toml")
    prepare.run(prepare.TOOLS / f"RSPRecomp{prepare.EXE}", prepare.CONFIG / "ut_njpgdspMain.toml")
    print(f"\ndone, now build with cmake, see BUILDING_UT.md. The rom to play with is {gen / 'ut.z64'}")


if __name__ == "__main__":
    main()
