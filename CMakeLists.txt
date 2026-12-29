cmake_minimum_required(VERSION 3.20)
# Static C++ runtime on Windows, as freetype.lib is built
set(CMAKE_POLICY_DEFAULT_CMP0091 NEW)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
project(UTRecompiled LANGUAGES C CXX)

set(CMAKE_C_STANDARD 17)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
cmake_policy(SET CMP0135 NEW)

if (WIN32)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -D_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR")
    add_compile_definitions(NOMINMAX)
    list(APPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/lib/") # FindFreetype.cmake
    add_compile_definitions(__PRFCHWINTRIN_H) # RT64's SDL makes a function that newer clangs have built in
endif()

set(RT64_STATIC TRUE)
set(RT64_SDL_WINDOW_VULKAN TRUE)
add_compile_definitions(HLSL_CPU)
if (NOT WIN32)
    add_compile_definitions(RT64_SDL_WINDOW_VULKAN)
endif()
add_subdirectory(lib/rt64 ${CMAKE_BINARY_DIR}/rt64)
target_include_directories(rt64 PRIVATE ${CMAKE_BINARY_DIR}/rt64/src)
# the bundled ImGui trips a warning that newer clangs treat as an error
if (CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    set_source_files_properties(lib/rt64/src/contrib/imgui/imgui_widgets.cpp TARGET_DIRECTORY rt64 PROPERTIES COMPILE_OPTIONS -Wno-uninitialized-const-pointer)
endif()
set(BUILD_SHARED_LIBS OFF)
add_subdirectory(lib/N64ModernRuntime)

set(GEN ${CMAKE_SOURCE_DIR}/build/gen)
if (NOT EXISTS ${GEN}/game/recomp_overlays.inl)
    message(FATAL_ERROR "The game's code hasn't been generated, run tools/prepare_ut.py first. See BUILDING_UT.md.")
endif()

# the recompiled game
file(GLOB GAME_SOURCES CONFIGURE_DEPENDS ${GEN}/game/*.c ${GEN}/game/*.cpp)
add_library(RecompiledFuncs STATIC ${GAME_SOURCES})
target_compile_options(RecompiledFuncs PRIVATE -fno-strict-aliasing -Wno-unused-variable -Wno-implicit-function-declaration)
target_include_directories(RecompiledFuncs PRIVATE
    lib/N64ModernRuntime/ultramodern/include
    lib/N64ModernRuntime/librecomp/include
    lib/N64ModernRuntime/N64Recomp/include
)

# the menus, from tmlrecomp
set(RMLUI_SVG_PLUGIN OFF CACHE BOOL "" FORCE)
set(RMLUI_TESTS_ENABLED OFF CACHE BOOL "" FORCE)
add_subdirectory(lib/RmlUi)
# its headers count on others bringing in cstdint
foreach(target rmlui_core rmlui_debugger)
    if(TARGET ${target})
        if (MSVC)
            target_compile_options(${target} PUBLIC $<$<COMPILE_LANGUAGE:CXX>:/FIcstdint>)
        else()
            target_compile_options(${target} PUBLIC $<$<COMPILE_LANGUAGE:CXX>:-include$<SEMICOLON>cstdint>)
        endif()
    endif()
endforeach()

# Add-ons of one's own, see src/ut/addon.h
file(GLOB ADDON_SOURCES CONFIGURE_DEPENDS private/*.cpp)
set_source_files_properties(${ADDON_SOURCES} PROPERTIES INCLUDE_DIRECTORIES ${CMAKE_SOURCE_DIR}/src/ut)

add_executable(UTRecompiled ${ADDON_SOURCES} src/ut/main.cpp src/ut/render.cpp src/ut/ap_client.cpp src/ut/ap_game.cpp src/ut/randomizer.cpp src/ut/smooth.cpp src/ut/aim.cpp
    src/ut/menu.cpp src/ut/options.cpp src/ut/ui_bindings.cpp src/ut/features.cpp src/ut/hud.cpp src/ut/skip.cpp src/ut/text.cpp src/ut/enemies.cpp src/ut/dpad.cpp src/ut/hitch.cpp src/ut/debug.cpp src/ut/link_model.cpp src/ut/link_voice.cpp src/ut/stamina.cpp
    src/ut/extras.cpp
    src/ut/talk.cpp
    src/ut/steam.cpp src/ut/update.cpp
    src/ut/visor.cpp
    src/ut/darkness.cpp
    src/ut/objects.cpp
    src/ut/aspect.cpp
    src/ut/wizrobe.cpp
    src/ut/zol.cpp
    src/ut/magic.cpp
    src/ut/setup.cpp
    src/ut/bed.cpp
    src/ut/hearts.cpp
    src/ut/game_over.cpp
    src/ut/pinwheel.cpp src/ut/mods.cpp src/ut/rom.cpp
    src/ui/ui_assets.cpp src/ui/ui_booklet.cpp src/ui/ui_components.cpp src/ui/ui_config.cpp src/ui/ui_dialog.cpp src/ui/ui_input.cpp src/ui/ui_launcher.cpp
    src/ui/ui_menu_bindings.cpp src/ui/ui_menu_input.cpp
    src/ui/ui_overlay.cpp src/ui/ui_renderer.cpp src/ui/ui_rml_hacks.cpp src/ui/ui_runes.cpp
    src/ui/ui_state.cpp src/ui/ui_toast.cpp
    lib/RmlUi/Backends/RmlUi_Platform_SDL.cpp
    ${GEN}/rsp/aspMain.cpp ${GEN}/rsp/njpgdspMain.cpp)
target_compile_options(UTRecompiled PRIVATE -fno-strict-aliasing -fms-extensions)
if (CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|amd64|AMD64")
    target_compile_options(UTRecompiled PRIVATE -march=nehalem)
endif()
target_include_directories(UTRecompiled PRIVATE
    include
    lib/RmlUi/Include
    lib/RmlUi/Backends
    ${CMAKE_BINARY_DIR}/shaders
    ${GEN}
    lib/N64ModernRuntime/N64Recomp/include
    lib/rt64/include
    lib/rt64/src
    lib/rt64/src/rhi
    lib/rt64/src/render
    lib/rt64/src/contrib
    lib/rt64/src/contrib/hlslpp/include
    lib/rt64/src/contrib/dxc/inc
    lib/rt64/src/contrib/nativefiledialog-extended/src/include
    ${CMAKE_BINARY_DIR}/rt64/src
)
# names in the backtrace of a crash
set_target_properties(UTRecompiled PROPERTIES ENABLE_EXPORTS ON)

find_package(SDL2 REQUIRED)
find_package(Threads REQUIRED)
# For the launcher's update check
add_custom_target(build_commit COMMAND ${CMAKE_COMMAND} -DSOURCE=${CMAKE_SOURCE_DIR} -DOUT=${CMAKE_BINARY_DIR}/commit/build_commit.h
    -P ${CMAKE_SOURCE_DIR}/tools/cmake/build_commit.cmake BYPRODUCTS ${CMAKE_BINARY_DIR}/commit/build_commit.h)
add_dependencies(UTRecompiled build_commit)
set_source_files_properties(src/ut/update.cpp PROPERTIES INCLUDE_DIRECTORIES ${CMAKE_BINARY_DIR}/commit)

find_package(OpenSSL REQUIRED)
target_link_libraries(UTRecompiled PRIVATE RecompiledFuncs librecomp ultramodern rt64 nfd RmlUi::Core SDL2::SDL2 Threads::Threads
    OpenSSL::SSL OpenSSL::Crypto
    ${CMAKE_DL_LIBS})

if (WIN32)
    target_link_libraries(UTRecompiled PRIVATE winmm.lib ws2_32.lib crypt32.lib)
    set_source_files_properties(src/ut/bed.cpp src/ut/extras.cpp src/ut/features.cpp src/ut/visor.cpp
        PROPERTIES COMPILE_OPTIONS "/FI${CMAKE_SOURCE_DIR}/src/ut/windows_names.h")
    if (CMAKE_CROSSCOMPILING)
        target_compile_definitions(UTRecompiled PRIVATE UT_UNSIGNED_DXIL) # only the shader compiler for Windows signs them
    endif()
    set_target_properties(UTRecompiled PROPERTIES LINK_FLAGS_RELEASE "/SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup")
endif()

# For DXC
set(DXC_COMMON_OPTS "-I${PROJECT_SOURCE_DIR}/src")
set(DXC_DXIL_OPTS "-Wno-ignored-attributes")
set(DXC_SPV_OPTS "-spirv" "-fspv-target-env=vulkan1.0" "-fvk-use-dx-layout")
set(DXC_PS_OPTS "${DXC_COMMON_OPTS}" "-E" "PSMain" "-T ps_6_0" "-D DYNAMIC_RENDER_PARAMS")
set(DXC_VS_OPTS "${DXC_COMMON_OPTS}" "-E" "VSMain" "-T vs_6_0" "-D DYNAMIC_RENDER_PARAMS" "-fvk-invert-y")
set(DXC_CS_OPTS "${DXC_COMMON_OPTS}" "-E" "CSMain" "-T cs_6_0")
set(DXC_GS_OPTS "${DXC_COMMON_OPTS}" "-E" "GSMain" "-T gs_6_0")
set(DXC_RT_OPTS "${DXC_COMMON_OPTS}" "-D" "RT_SHADER" "-T" "lib_6_3" "-fspv-target-env=vulkan1.1spirv1.4" "-fspv-extension=SPV_KHR_ray_tracing" "-fspv-extension=SPV_EXT_descriptor_indexing")

if (${WIN32})
    set(DXC "${PROJECT_SOURCE_DIR}/lib/rt64/src/contrib/dxc/bin/x64/dxc.exe")
    add_compile_definitions(NOMINMAX)
else()
    if (APPLE)
        # Apple's binary is universal, so it'll work on both x86_64 and arm64
        set(DXC "DYLD_LIBRARY_PATH=${PROJECT_SOURCE_DIR}/lib/rt64/src/contrib/dxc/lib/arm64" "${PROJECT_SOURCE_DIR}/lib/rt64/src/contrib/dxc/bin/arm64/dxc-macos")
        if (CMAKE_SIZEOF_VOID_P EQUAL 8 AND CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|amd64|AMD64")
            set(SPIRVCROSS "DYLD_LIBRARY_PATH=${PROJECT_SOURCE_DIR}/lib/rt64/src/contrib/spirv-cross/lib/x64" "${PROJECT_SOURCE_DIR}/lib/rt64//src/contrib/spirv-cross/bin/x64/spirv-cross")
        else()
            set(SPIRVCROSS "DYLD_LIBRARY_PATH=${PROJECT_SOURCE_DIR}/lib/rt64/src/contrib/spirv-cross/lib/arm64" "${PROJECT_SOURCE_DIR}/lib/rt64//src/contrib/spirv-cross/bin/x64/spirv-cross")
        endif()
    else()
        if (CMAKE_SIZEOF_VOID_P EQUAL 8 AND CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|amd64|AMD64")
            set(DXC "LD_LIBRARY_PATH=${PROJECT_SOURCE_DIR}/lib/rt64/src/contrib/dxc/lib/x64" "${PROJECT_SOURCE_DIR}/lib/rt64/src/contrib/dxc/bin/x64/dxc-linux")
        else()
            set(DXC "LD_LIBRARY_PATH=${PROJECT_SOURCE_DIR}/lib/rt64/src/contrib/dxc/lib/arm64" "${PROJECT_SOURCE_DIR}/lib/rt64/src/contrib/dxc/bin/arm64/dxc-linux")
        endif()
    endif()
endif()

if (CMAKE_CROSSCOMPILING AND DEFINED RT64_HOST_DXC)
    set(DXC ${RT64_HOST_DXC})
endif()

build_vertex_shader(UTRecompiled "shaders/InterfaceVS.hlsl" "shaders/InterfaceVS.hlsl")
build_pixel_shader(UTRecompiled "shaders/InterfacePS.hlsl" "shaders/InterfacePS.hlsl")

# the menus look for their files next to the program
file(CREATE_LINK ${CMAKE_SOURCE_DIR}/assets ${CMAKE_BINARY_DIR}/assets SYMBOLIC)
