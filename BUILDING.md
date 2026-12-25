# Building

## Requirements

* An Ocarina of Time NTSC 1.0 ROM (`.z64`, `.v64`, or `.n64`, SHA-1 `ad69c91157f6705e8ab06c79fe08aad47bb57ba7`)
* Python 3.10 or newer, CMake 3.20 or newer, and Ninja

### macOS

Install Xcode from the App Store, then:

```bash
xcode-select --install
sudo xcode-select -s /Applications/Xcode.app
xcodebuild -downloadComponent MetalToolchain
brew install cmake ninja llvm lld sdl2 freetype
```

### Windows

Install Visual Studio 2022 or newer with the "Desktop development with C++" workload and the "C++ Clang Compiler for Windows" component, then:

```
winget install LLVM.LLVM --version 18.1.8
winget install ezwinports.make Ninja-build.Ninja Python.Python.3.12 Git.Git
```

LLVM has to be 18 (`winget uninstall LLVM.LLVM` first if you have a newer one). Before cloning:

```
git config --global core.autocrlf false
```

Once those are installed, open a new "x64 Native Tools Command Prompt" from Visual Studio and run everything below in it, starting with:

```
set PATH=%PATH%;%VCINSTALLDIR%Tools\Llvm\x64\bin
```

## Prepare the source

On macOS:

```bash
git clone --recurse-submodules https://github.com/Zelllll/tmlrecomp.git
cd tmlrecomp
python3 -m venv .venv
.venv/bin/pip install spimdisasm rabbitizer crunch64
.venv/bin/python tools/prepare.py path/to/oot-ntsc-1.0.z64
```

On Windows:

```
git clone --recurse-submodules https://github.com/Zelllll/tmlrecomp.git
cd tmlrecomp
py -m venv .venv
.venv\Scripts\pip install spimdisasm rabbitizer crunch64
.venv\Scripts\python tools\prepare.py C:\path\to\oot-ntsc-1.0.z64
```

## Build

On macOS:

```bash
cmake -S . -B build/app -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
    -DCMAKE_C_COMPILER=/usr/bin/clang -DCMAKE_CXX_COMPILER=/usr/bin/clang++ \
    -DPATCHES_C_COMPILER=$(brew --prefix llvm)/bin/clang \
    -DPATCHES_LD=$(brew --prefix lld)/bin/ld.lld \
    -DCMAKE_PROJECT_FMT_INCLUDE=$PWD/tools/cmake/fmt_std.cmake \
    "-DCMAKE_CXX_FLAGS=-include cstdlib -include cmath"
cmake --build build/app --target TMLRecompiled
```

On Windows:

```
cmake -S . -B build/win -G Ninja -DCMAKE_BUILD_TYPE=Release ^
    -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl ^
    "-DPATCHES_C_COMPILER=C:/Program Files/LLVM/bin/clang.exe" ^
    "-DPATCHES_LD=C:/Program Files/LLVM/bin/ld.lld.exe" ^
    "-DCMAKE_PROJECT_FMT_INCLUDE=%CD%/tools/cmake/fmt_std.cmake"
cmake --build build/win --target TMLRecompiled
```

The build generates the game's code from the ROM, and again whenever `tools/recomp/tml.toml` changes.

Open the app in `build/app`, or on Windows run `build\win\TMLRecompiled.exe` from the repo root. When asked, pick your OoT ROM.

## Cross compiling for Windows

From macOS, with [xwin](https://github.com/Jake-Shadle/xwin):

```bash
brew install xwin
xwin --accept-license --arch x86_64 splat --use-winsysroot-style --output ~/.xwin
for d in ~/.xwin/VC/Tools/MSVC/*/lib ~/.xwin/"Windows Kits"/10/Lib/*/um ~/.xwin/"Windows Kits"/10/Lib/*/ucrt; do ln -sfn x86_64 "$d/x64"; done

mkdir -p build/host-tools
clang++ -std=c++17 -O2 lib/rt64/src/tools/file_to_c/file_to_c.cpp -o build/host-tools/file_to_c

DXC=$PWD/lib/rt64/src/contrib/dxc
cmake -S . -B build/win -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE=$PWD/tools/cmake/windows-cross.cmake \
    "-DRT64_HOST_DXC=DYLD_LIBRARY_PATH=$DXC/lib/arm64;$DXC/bin/arm64/dxc-macos" \
    -DPATCHES_C_COMPILER=$(brew --prefix llvm)/bin/clang \
    -DPATCHES_LD=$(brew --prefix lld)/bin/ld.lld \
    -DCMAKE_PROJECT_FMT_INCLUDE=$PWD/tools/cmake/fmt_std.cmake
cmake --build build/win --target TMLRecompiled
```

## Release builds

Mac release builds are universal:

```bash
tools/macos_deps.sh
cmake -S . -B build/mac-release -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64" \
    -DCMAKE_PREFIX_PATH=$PWD/build/deps/prefix ...the other macOS options above...
cmake --build build/mac-release --target TMLRecompiled
```

Build Windows the same way in `build/win-release`, then `tools/package.sh` zips both into `build/release`. For a Windows build made on Windows, copy `TMLRecompiled.exe`, `SDL2.dll`, `dxcompiler.dll` and `dxil.dll` into `build/win-release` first.

There's an experimental [Linux AppImage script](tools/packaging/linux/appimage.sh).

## Formatting

```bash
git ls-files 'src/*' 'include/*' 'patches/*.[ch]' | grep -E '\.(c|cpp|h|hpp|mm)$' | grep -v promptfont.h | xargs clang-format -i
```

## Refreshing the decomp symbols

From a `gc-eu-mq-dbg` build of the [oot decomp](https://github.com/zeldaret/oot):

```bash
python3 tools/dump_decomp_syms.py path/to/oot/build/gc-eu-mq-dbg/oot-gc-eu-mq-dbg.elf tools/data
```
