# Cross compiles the Windows build from macOS or Linux with clang-cl and the MSVC libraries from xwin:
#   xwin --accept-license splat --use-winsysroot-style --output ~/.xwin
# Tools that run during the build (file_to_c, dxc) have to be native ones, see BUILDING.md.

set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR AMD64)

if(NOT DEFINED LLVM_BIN)
    set(LLVM_BIN /opt/homebrew/opt/llvm/bin)
endif()
if(NOT DEFINED LLD_BIN)
    set(LLD_BIN /opt/homebrew/opt/lld/bin)
endif()
if(NOT DEFINED XWIN_DIR)
    set(XWIN_DIR $ENV{HOME}/.xwin)
endif()

set(CMAKE_C_COMPILER ${LLVM_BIN}/clang-cl)
set(CMAKE_CXX_COMPILER ${LLVM_BIN}/clang-cl)
set(CMAKE_LINKER ${LLD_BIN}/lld-link)
set(CMAKE_AR ${LLVM_BIN}/llvm-lib)
set(CMAKE_RC_COMPILER ${LLVM_BIN}/llvm-rc)
set(CMAKE_MT ${LLVM_BIN}/llvm-mt)

set(CROSS_FLAGS "/winsysroot \"${XWIN_DIR}\" --target=x86_64-pc-windows-msvc")
set(CMAKE_C_FLAGS_INIT "${CROSS_FLAGS}")
set(CMAKE_CXX_FLAGS_INIT "${CROSS_FLAGS}")
# llvm-mt can't merge manifests without libxml2, and nothing here needs one
set(CMAKE_EXE_LINKER_FLAGS_INIT "/winsysroot:${XWIN_DIR} /manifest:no")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "/winsysroot:${XWIN_DIR} /manifest:no")
set(CMAKE_MODULE_LINKER_FLAGS_INIT "/winsysroot:${XWIN_DIR} /manifest:no")

# xwin only fetches the release crt
set(CMAKE_TRY_COMPILE_CONFIGURATION Release)

set(CMAKE_CROSSCOMPILING_EMULATOR ${CMAKE_CURRENT_LIST_DIR}/run_host_tool.sh)

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
