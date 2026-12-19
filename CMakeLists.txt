cmake_minimum_required(VERSION 3.20)
project(dod3
    VERSION 0.8.10
    LANGUAGES C CXX
    DESCRIPTION "Drakengard 3 (PS3) recompiled for Windows, macOS and Linux"
)
# The port's own version, apart from the game's (the 1.01 update): the
# numbers above go into the Windows version block, and this label is what
# people see -- the installer, the log's first line, the release name.
set(DOD3_VERSION_LABEL "0.8.10 alpha")
if(APPLE)
    enable_language(OBJCXX)   # src/os/macos/setup_mac.mm
endif()
# A games console (the runtime's PS3RECOMP_CONSOLE, which a console's
# toolchain file sets: ps5, or hosttest for a console's rules on Linux; see
# ps3recomp/docs/PS5.md and docs/CONSOLES.md): no SDL, no launcher and no
# setup window, the runtime's Vulkan engine on the console's display, the
# game's files in the folder the console gives the title.
if(PS3RECOMP_CONSOLE)
    set(DOD3_HOST_CONSOLE ON)
else()
    set(DOD3_HOST_CONSOLE OFF)
endif()
# Linux: the renderer is the draw engine over Vulkan (the runtime's
# rsx_vulkan_engine.c, the one Windows runs with RSX_BACKEND=vulkan) in an
# SDL3 window, and the setup's window is SDL3 too (src/ui/ui_linux.cpp).
# Android builds the same way (it is __linux__ too): SDL3's activity, window,
# input and audio, the Vulkan engine, and the Linux layer's data folder with
# Android's own (src/os/linux/setup_linux.cpp). The NDK's toolchain file and
# tools/build_android_deps.sh's prefix make the build (docs/ANDROID.md).
if((CMAKE_SYSTEM_NAME STREQUAL "Linux" OR ANDROID) AND NOT DOD3_HOST_CONSOLE)
    set(DOD3_LINUX ON)
else()
    set(DOD3_LINUX OFF)
endif()

# ---------------------------------------------------------------------------
# Standards
# ---------------------------------------------------------------------------
set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Prefer Ninja if available
if(NOT CMAKE_GENERATOR MATCHES "Ninja" AND NOT DEFINED ENV{CMAKE_GENERATOR})
    message(STATUS "Tip: use -G Ninja for faster builds")
endif()

# ---------------------------------------------------------------------------
# The two directories this project is built from
# ---------------------------------------------------------------------------
# PS3RECOMP_DIR is the toolkit checkout: include/, runtime/, libs/, tools/.
# RECOMP_DIR is where the lifter's output for THIS game lives. They are
# separate on purpose -- a port keeps its generated code in its own tree and
# points at whatever toolkit checkout it is building against:
#
#   cmake -B build -G Ninja \
#         -DPS3RECOMP_DIR=/path/to/ps3recomp \
#         -DRECOMP_DIR=/path/to/my_game/recompiled
#
if(NOT DEFINED PS3RECOMP_DIR)
    # Default: the ps3recomp submodule in this repo
    set(PS3RECOMP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/ps3recomp")
endif()
get_filename_component(PS3RECOMP_DIR "${PS3RECOMP_DIR}" ABSOLUTE)

# The EBOOT the lift is from: 101 (the 1.01 update, lifted into
# recompiled_101/; the default, and the version the port is built and tested
# for) or 100 (BLUS31197 1.00, the disc, recompiled/; kept for comparison,
# not maintained). src/cpu/eboot.h holds every address the port's own code
# knows, per version. A 1.00 build sits beside the 1.01 one:
#   cmake -B build_100 -G Ninja -DDOD3_EBOOT=100
set(DOD3_EBOOT 101 CACHE STRING "EBOOT version the lift is from: 101 or 100")
set_property(CACHE DOD3_EBOOT PROPERTY STRINGS 100 101)
if(DOD3_EBOOT STREQUAL "101")
    set(_dod3_recomp_default "${CMAKE_CURRENT_SOURCE_DIR}/recompiled_101")
else()
    set(_dod3_recomp_default "${CMAKE_CURRENT_SOURCE_DIR}/recompiled")
endif()
set(RECOMP_DIR "${_dod3_recomp_default}" CACHE PATH
    "Directory holding the lifter's output: ppu_recomp.h and the lifted sources")
get_filename_component(RECOMP_DIR "${RECOMP_DIR}" ABSOLUTE)

message(STATUS "ps3recomp SDK:   ${PS3RECOMP_DIR}")
message(STATUS "Lifted output:   ${RECOMP_DIR}")

if(NOT EXISTS "${RECOMP_DIR}/ppu_recomp.h")
    message(FATAL_ERROR
        "No ppu_recomp.h in ${RECOMP_DIR}.\n"
        "That header and the lifted sources beside it are what "
        "tools/ppu_lifter.py writes. Run the lifter, drop its output there, "
        "or point -DRECOMP_DIR= at wherever it already is.")
endif()
# The lift must be the version's. A build folder keeps RECOMP_DIR in its
# cache, so one configured for the other version would build 1.01 code
# against the 1.00 lift and fail at link; the hooked functions' lifted
# bodies tell the two apart.
if(DOD3_EBOOT STREQUAL "101")
    set(_dod3_lift_mark "func_00EE7728_lifted")
else()
    set(_dod3_lift_mark "func_00EE6538_lifted")
endif()
file(STRINGS "${RECOMP_DIR}/ppu_recomp.h" _dod3_lift_hit REGEX "${_dod3_lift_mark}")
if(NOT _dod3_lift_hit)
    message(FATAL_ERROR
        "${RECOMP_DIR} is not a ${DOD3_EBOOT} lift: no ${_dod3_lift_mark} in its ppu_recomp.h. "
        "Pass -DRECOMP_DIR=<the ${DOD3_EBOOT} lift>, or configure a fresh build folder.")
endif()

# The lifted files as the lifter wrote them. A build notices a fresh lift into
# the same folder by itself: they are inputs of the configure step, which
# makes the hooked lift and the pieces (below) from them again.
file(GLOB _dod3_lift_files "${RECOMP_DIR}/ppu_recomp.h" "${RECOMP_DIR}/ppu_recomp_*.c" "${RECOMP_DIR}/ppu_recomp_*.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_dod3_lift_files})

# DOD3_DECOMP: native bodies for hooked lifted functions from the decomp/
# submodule (github.com/soyjxck/dod3-decomp, src/cpu/decomp.h). On by default
# when the submodule is checked out: a release is built with them, and a
# build that has them runs the lifted bodies instead with DOD3_DECOMP=lifted
# in the environment. Each configure runs its tools/gen.py on RECOMP_DIR,
# which stays as it is: the lift with the hooked functions renamed goes to
# <build>/recompiled_hooked and is what this build compiles; the hooks and the
# check's copies go to decomp/src/gen (not in git there). Configure again
# after adding a body or changing a D3FN line. DOD3_DECOMP_DIR (below) is the
# same by hand, for another checkout.
set(DOD3_DECOMP_DIR "" CACHE PATH "Folder of native bodies for hooked lifted functions (empty: none)")
if(DOD3_EBOOT STREQUAL "101" AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/decomp/tools/gen.py" AND NOT DOD3_DECOMP_DIR)
    set(_dod3_decomp_default ON)
else()
    set(_dod3_decomp_default OFF)
endif()
option(DOD3_DECOMP "Native bodies from the decomp/ submodule (runs its tools/gen.py on RECOMP_DIR)"
       ${_dod3_decomp_default})
if(DOD3_DECOMP AND NOT DOD3_EBOOT STREQUAL "101")
    message(FATAL_ERROR "Native bodies require EBOOT 1.01. Configure 1.00 with -DDOD3_DECOMP=OFF.")
endif()
# DOD3_DECOMP_CHECK: with them, gen.py's copies of lifted bodies that the
# DOD3_DECOMP=check mode runs to compare (decomp/src/gen/check_NN.cpp). Off on
# a console: the copies declare the trampoline as a C++ thread-local of
# another unit (extern thread_local t_chk_tramp), which leaves a weak
# _ZTH11t_chk_tramp import that the PlayStation 5's link refuses (no module
# exports it); gen.py --no-check leaves them out, and the other modes stay.
if(DOD3_HOST_CONSOLE)
    set(_dod3_check_default OFF)
else()
    set(_dod3_check_default ON)
endif()
option(DOD3_DECOMP_CHECK "With DOD3_DECOMP: the check's copies of lifted bodies (DOD3_DECOMP=check)"
       ${_dod3_check_default})
if(DOD3_DECOMP)
    if(DOD3_DECOMP_DIR)
        message(FATAL_ERROR "DOD3_DECOMP and DOD3_DECOMP_DIR are two ways to the same: give one of them "
                            "(-DDOD3_DECOMP=OFF with DOD3_DECOMP_DIR, or -DDOD3_DECOMP_DIR= with DOD3_DECOMP).")
    endif()
    set(_dod3_decomp_root "${CMAKE_CURRENT_SOURCE_DIR}/decomp")
    if(NOT EXISTS "${_dod3_decomp_root}/tools/gen.py")
        message(FATAL_ERROR "DOD3_DECOMP: no decomp/tools/gen.py. Fetch the submodule: git submodule update --init decomp")
    endif()
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    set(_dod3_hooked "${CMAKE_BINARY_DIR}/recompiled_hooked")
    set(_dod3_gen_args)
    set(_dod3_gen_note "")
    if(NOT DOD3_DECOMP_CHECK)
        list(APPEND _dod3_gen_args --no-check)
        set(_dod3_gen_note " --no-check")
    endif()
    message(STATUS "Native bodies:   decomp/tools/gen.py${_dod3_gen_note}, ${RECOMP_DIR} -> ${_dod3_hooked}")
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -E env "D3_LIFT=${RECOMP_DIR}" "D3_LIFT_OUT=${_dod3_hooked}"
                "D3_DB=${CMAKE_BINARY_DIR}/decomp_db" "${Python3_EXECUTABLE}" -I tools/gen.py ${_dod3_gen_args}
        WORKING_DIRECTORY "${_dod3_decomp_root}"
        RESULT_VARIABLE _dod3_gen_result)
    if(NOT _dod3_gen_result EQUAL 0)
        message(FATAL_ERROR "DOD3_DECOMP: decomp/tools/gen.py failed (${_dod3_gen_result})")
    endif()
    # From here on the build's lift is the hooked one; the cache keeps the original.
    set(RECOMP_DIR "${_dod3_hooked}")
    set(_dod3_decomp_src "${_dod3_decomp_root}/src")
endif()

# The lifted translation units. A game's lift is hundreds of generated files,
# so they are globbed rather than listed (a fresh lift with another number of
# files is seen at the next build, as is any change to the lift, above).
file(GLOB RECOMP_SOURCES CONFIGURE_DEPENDS
    "${RECOMP_DIR}/*.c"
    "${RECOMP_DIR}/*.cpp"
)
if(NOT RECOMP_SOURCES)
    message(FATAL_ERROR
        "${RECOMP_DIR} has a ppu_recomp.h but no .c or .cpp beside it. The "
        "lifted functions and the function table live in those; without them "
        "there is nothing to run.")
endif()
list(LENGTH RECOMP_SOURCES RECOMP_SOURCE_COUNT)
message(STATUS "Lifted sources:  ${RECOMP_SOURCE_COUNT} file(s)")
# DOD3_LIFT_PARTS: each lifted file (ppu_recomp_NNN.cpp, 35 to 50 MB) is
# compiled as this many translation units, cut between two functions by
# tools/split_lift.py at configure time into <build>/recompiled_parts/<k>/.
# A whole file takes one to three minutes and GBs of memory to compile, so a
# machine can only build a few at once; the pieces take a quarter of that
# each and build many at once. They hold the same functions, compiled with
# the same options (the compiler just cannot inline a function into a caller
# in another piece). 1 (the default) compiles the files as the lifter wrote
# them, as every release has been built: a timed comparison found no
# difference in speed within its noise, which is not proof there is none.
set(DOD3_LIFT_PARTS 1 CACHE STRING "Compile each lifted file as this many translation units (1: as the lifter wrote it)")
set(_dod3_lift_units ${RECOMP_SOURCES})
list(FILTER _dod3_lift_units INCLUDE REGEX "/ppu_recomp_[0-9]+\\.(c|cpp)$")
if(DOD3_LIFT_PARTS GREATER 1 AND _dod3_lift_units)
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    execute_process(
        COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/tools/split_lift.py"
                "${CMAKE_BINARY_DIR}/recompiled_parts" ${DOD3_LIFT_PARTS} ${_dod3_lift_units}
        RESULT_VARIABLE _dod3_split_result)
    if(NOT _dod3_split_result EQUAL 0)
        message(FATAL_ERROR "DOD3_LIFT_PARTS: tools/split_lift.py failed (${_dod3_split_result})")
    endif()
    list(REMOVE_ITEM RECOMP_SOURCES ${_dod3_lift_units})
    file(STRINGS "${CMAKE_BINARY_DIR}/recompiled_parts/pieces.txt" _dod3_lift_pieces ENCODING UTF-8)
    list(APPEND RECOMP_SOURCES ${_dod3_lift_pieces})
    list(LENGTH _dod3_lift_pieces _n_pieces)
    message(STATUS "Lifted units:    ${_n_pieces} (DOD3_LIFT_PARTS ${DOD3_LIFT_PARTS})")
else()
    file(REMOVE_RECURSE "${CMAKE_BINARY_DIR}/recompiled_parts")
endif()

# ---------------------------------------------------------------------------
# ps3recomp runtime library
# ---------------------------------------------------------------------------
# Built from source as a subdirectory rather than imported as a prebuilt
# archive. A static library carries none of its own link requirements, so an
# imported one arrives without SDL3, pthreads, the Metal frameworks or the
# Winsock/XInput imports -- the link then fails on every platform for a
# different reason. add_subdirectory hands all of that over with the target.
# Symbols for the host code on Windows (DOD3_PROF, DOD3_STALL_MS in
# src/os/win32/prof.cpp, and crash backtraces). The runtime's own option has to be
# in the cache before its CMakeLists reads it, hence here; the port's sources
# get /Z7 further down and the link gets /DEBUG.
option(DOD3_SYMBOLS "Debug info for the host code (Windows: /Z7 + /DEBUG)" ON)
if(WIN32 AND DOD3_SYMBOLS)
    set(PS3RECOMP_DEBUG_INFO ON CACHE BOOL "Compile the runtime with debug info" FORCE)
endif()
# Controllers through SDL3 on Windows as well. The runtime's default there is
# XInput, which sees Xbox-type pads only; SDL3 adds DualShock 4, DualSense,
# Switch Pro and the rest, wired or over Bluetooth, on the code path macOS
# already uses. SDL3 comes from vcpkg (sdl3:x64-windows) or from SDL's own
# package for Visual C++ (docs/BUILDING.md); SDL3.dll is copied beside
# dod3.exe further down.
if(WIN32)
    set(PS3RECOMP_PAD_SDL3 ON CACHE BOOL "Windows: read controllers through SDL3 instead of XInput" FORCE)
endif()
# Linux: DOD3_SDL3_STATIC=ON links SDL3's static library (the runtime's
# PS3RECOMP_SDL3_STATIC, which this sets): what a release does, so that it
# runs where the system has no SDL3, or an older one. The default is the
# shared library the SDL3 found gives (a system package's, say).
if(DOD3_LINUX)
    option(DOD3_SDL3_STATIC "Link SDL3 statically (a release build; needs an SDL3 built with SDL_STATIC=ON)" OFF)
    set(PS3RECOMP_SDL3_STATIC ${DOD3_SDL3_STATIC} CACHE BOOL "Link SDL3 statically (SDL3::SDL3-static)" FORCE)
endif()
# Linux: the Vulkan option builds the draw engine's Vulkan backend there too
# (it needs the Vulkan headers and glslang with SPIRV-Tools: Debian/Ubuntu
# libvulkan-dev glslang-dev glslang-tools spirv-tools).
if(DOD3_LINUX)
    set(PS3RECOMP_RSX_VULKAN ON CACHE BOOL "Build the Vulkan RSX backend (Linux)" FORCE)
    # nothing presents through Metal here: no spirv-cross in the release
    set(PS3RECOMP_MSL OFF CACHE BOOL "Build the HLSL -> MSL translator" FORCE)
endif()
# A console: the runtime brings the engine's console variant by itself (it
# stops at configure without the console's Vulkan headers and glslang).
if(DOD3_HOST_CONSOLE)
    set(PS3RECOMP_MSL OFF CACHE BOOL "Build the HLSL -> MSL translator" FORCE)
endif()
# The NoAVX2 build: a desktop build on x86-64 whose DOD3_X86_LEVEL (below) is
# given below x86-64-v3 -- x86-64-v2 for the release's NoAVX2 download. It
# has no FMA and no AVX2 instruction anywhere but in code that asks the
# processor first: the SPU code is built without -mfma (SSE4.1, the C
# runtime's fmaf(), which uses FMA3 where the processor has it) and the SPU
# regions as their stubs (spu_region.h: every hook says no and the lifted SPU
# code runs, as on the PlayStation 4). Its version says "NoAVX2", and its
# updater fetches the NoAVX2 download (gen/app_version.h).
# A console's rules on Linux (hosttest) given such a level takes the same
# path: -DDOD3_X86_LEVEL=x86-64-v2 runs the game without FMA and AVX2, as a
# PlayStation 4 compiles it (every lifted fmadd a call of the C library's
# fma()). btver2 itself, the PlayStation 4's processor, runs on AMD
# processors only: it has AMD's SSE4a, which the compiler uses.
# With clang-cl the level's cache entry is made here, with the default the
# lifted code's section gives it, so that the runtime can be told it below.
if(MSVC AND CMAKE_CXX_COMPILER_ID MATCHES "Clang" AND CMAKE_SYSTEM_PROCESSOR MATCHES "AMD64|x86_64")
    set(DOD3_X86_LEVEL "x86-64-v3" CACHE STRING
        "-march for the lifted PPU code on x86-64 (empty: baseline x86-64)")
endif()
set(DOD3_NOAVX2 OFF)
if((NOT DOD3_HOST_CONSOLE OR (PS3RECOMP_CONSOLE STREQUAL "hosttest" AND DOD3_X86_LEVEL))
   AND CMAKE_SYSTEM_PROCESSOR MATCHES "AMD64|x86_64"
   AND (NOT MSVC OR CMAKE_CXX_COMPILER_ID MATCHES "Clang")
   AND DEFINED DOD3_X86_LEVEL AND NOT DOD3_X86_LEVEL MATCHES "v3|v4|haswell|skylake|znver")
    set(DOD3_NOAVX2 ON)
    message(STATUS "Build:           NoAVX2 (DOD3_X86_LEVEL=${DOD3_X86_LEVEL})")
endif()
# The toolkit's own code -- the runtime, the renderer, the SPU interpreter's
# helpers (ps3recomp's PS3RECOMP_X86_LEVEL) -- at the lifted code's level in
# the Windows build for AVX2 processors, which refuses any other at start
# (main.cpp, DOD3_X86_V3); at its own SSE4.1 in the NoAVX2 build. The
# port's own sources keep SSE4.1, and main.cpp's check of the processor
# with them. The runtime keeps floating-point contraction off at any level.
if(MSVC AND CMAKE_CXX_COMPILER_ID MATCHES "Clang" AND CMAKE_SYSTEM_PROCESSOR MATCHES "AMD64|x86_64")
    if(DOD3_NOAVX2)
        set(_dod3_runtime_level "")
    else()
        set(_dod3_runtime_level "${DOD3_X86_LEVEL}")
    endif()
    set(PS3RECOMP_X86_LEVEL "${_dod3_runtime_level}" CACHE STRING
        "x86-64 level (-march) for the runtime's own code; empty: SSE4.1 alone" FORCE)
endif()
# The PlayStation 4: ps4-kit links the title (its runtime, the Vulkan driver,
# eboot.bin), so its CMake file comes in before the runtime is added, and the
# Vulkan headers are the ones its driver was built with. ps3recomp's
# docs/PS4.md has the toolchain; tools/package_ps4.sh the whole build.
if(PS3RECOMP_CONSOLE STREQUAL "ps4")
    if(NOT DEFINED ENV{PS4_KIT} OR NOT EXISTS "$ENV{PS4_KIT}/ps4-kit.cmake")
        message(FATAL_ERROR "PS4_KIT must name the ps4-kit checkout (ps3recomp/tools/ps4/env.sh sets it)")
    endif()
    set(PS4_KIT_NETFS OFF CACHE BOOL "ps4-kit's SMB/NFS file layer (needs libsmb2 and libnfs)")
    include("$ENV{PS4_KIT}/ps4-kit.cmake")
    if(NOT PS3RECOMP_VULKAN_INCLUDE_DIR)
        set(PS3RECOMP_VULKAN_INCLUDE_DIR "${PS4_MESA_SRC}/include" CACHE PATH
            "The Vulkan headers the console's driver was built with")
    endif()
endif()
add_subdirectory("${PS3RECOMP_DIR}" "${CMAKE_BINARY_DIR}/ps3recomp_sdk"
                 EXCLUDE_FROM_ALL)
# Android: custom Vulkan drivers through libadrenotools (third_party/
# libadrenotools, BSD-2-Clause; liblinkernsbypass). The runtime's Vulkan engine
# loads a driver from the app's files/drivers/<name> when RSX_VULKAN_DRIVER
# names one; the hook libraries are packaged beside libmain.so.
if(ANDROID)
    add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/third_party/libadrenotools"
                     "${CMAKE_BINARY_DIR}/libadrenotools")
    # The engine names adrenotools_open_libvulkan itself (rsx_vulkan_encode.inc),
    # and the library is linked into the app only ($<LINK_ONLY:>): its include
    # folders stay out of every object's compile flags, which a plain link to
    # ps3recomp_runtime's interface would put there.
    add_library(dod3_adrenotools INTERFACE)
    target_link_libraries(dod3_adrenotools INTERFACE "$<LINK_ONLY:adrenotools>")
    foreach(_hook IN ITEMS hook_impl main_hook file_redirect_hook gsl_alloc_hook)
        if(TARGET ${_hook})
            target_link_options(${_hook} PRIVATE -Wl,-z,max-page-size=16384)
        endif()
    endforeach()
endif()
# (the runtime's public PS3RECOMP_VULKAN_ENGINE_SDL says it built the engine:
# its option's variables stay in the subdirectory's scope)
if(DOD3_LINUX OR DOD3_HOST_CONSOLE)
    get_target_property(_rt_defs ps3recomp_runtime INTERFACE_COMPILE_DEFINITIONS)
endif()
if(DOD3_LINUX AND NOT "PS3RECOMP_VULKAN_ENGINE_SDL=1" IN_LIST _rt_defs)
    message(FATAL_ERROR "Linux: the renderer needs glslang (with SPIRV-Tools) for the game's shaders; "
                        "Debian/Ubuntu: apt install glslang-dev glslang-tools spirv-tools libvulkan-dev")
endif()
if(DOD3_HOST_CONSOLE AND NOT "PS3RECOMP_VULKAN_ENGINE_CONSOLE=1" IN_LIST _rt_defs)
    message(FATAL_ERROR "PS3RECOMP_CONSOLE=${PS3RECOMP_CONSOLE}: this ps3recomp has no console variant of the "
                        "Vulkan engine (PS3RECOMP_VULKAN_ENGINE_CONSOLE)")
endif()

# ---------------------------------------------------------------------------
# The HLE NID table
# ---------------------------------------------------------------------------
# Maps each firmware import NID onto the handler in the runtime that answers
# it. A port may keep a hand-curated one beside its lift; otherwise generate
# the canonical every-module table, which is what the toolkit's own boot
# harness uses.
if(EXISTS "${RECOMP_DIR}/ppu_hle_nids.cpp")
    set(HLE_NID_TABLE "${RECOMP_DIR}/ppu_hle_nids.cpp")
    message(STATUS "HLE NID table:   ${HLE_NID_TABLE}")
else()
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    set(HLE_NID_TABLE "${CMAKE_CURRENT_BINARY_DIR}/ppu_hle_nids.cpp")
    # The table is read out of the library sources, so it is made again when
    # one of them changes: a table older than the sources names functions that
    # are gone (the v0.17 merge renamed cellFiber's, and the link failed) and
    # leaves new ones unregistered, which the HLE then fakes as CELL_OK.
    file(GLOB HLE_NID_SOURCES CONFIGURE_DEPENDS "${PS3RECOMP_DIR}/libs/*/*.c")
    add_custom_command(
        OUTPUT "${HLE_NID_TABLE}"
        COMMAND "${Python3_EXECUTABLE}"
                "${PS3RECOMP_DIR}/tools/gen_hle_nids.py"
                --out "${HLE_NID_TABLE}" --all
        DEPENDS "${PS3RECOMP_DIR}/tools/gen_hle_nids.py"
                "${PS3RECOMP_DIR}/tools/nid_database.py"
                ${HLE_NID_SOURCES}
        COMMENT "Generating the HLE NID -> handler table")
    message(STATUS "HLE NID table:   generated (every module)")
endif()

# ---------------------------------------------------------------------------
# The game executable
# ---------------------------------------------------------------------------
# The PPU boot scaffold is compiled here rather than taken from the runtime
# library: every one of these files #includes the lifter's per-game
# ppu_recomp.h, so they can only be built against a particular lift.
set(PS3RECOMP_SCAFFOLD
    "${PS3RECOMP_DIR}/runtime/ppu/ppu_loader.cpp"
    "${PS3RECOMP_DIR}/runtime/ppu/ppu_hle.cpp"
    "${PS3RECOMP_DIR}/runtime/ppu/ppu_fs.cpp"
    "${PS3RECOMP_DIR}/runtime/ppu/ppu_sysprx.cpp"
)

# ---------------------------------------------------------------------------
# Lifted SPU images (optional)
# ---------------------------------------------------------------------------
# A title that runs SPU work gets its images lifted into <SPU_DIR>/<image>/ by
# tools/spu_lifter.py, with a registration TU generated by
# tools/build_spu_workloads.py. cellSpurs dispatches them by content
# fingerprint, so the generated table is keyed to the images THIS build ships:
# a table generated from another release registers signatures that can never
# match, which is worse than shipping none. Both the table and the job-module
# registry self-register from constructors and are therefore optional -- a tree
# that has not lifted its SPU images yet configures and links without them.
set(SPU_DIR "${CMAKE_CURRENT_SOURCE_DIR}/spu" CACHE PATH
    "Directory holding the lifted SPU images (<SPU_DIR>/<image>/spu_recomp.c)")
option(PORT_ENABLE_SPU "Compile and register the title's lifted SPU images" ON)

set(SPU_SOURCES "")
if(PORT_ENABLE_SPU)
    file(GLOB SPU_LIFTED CONFIGURE_DEPENDS "${SPU_DIR}/*/spu_recomp.c")
    if(SPU_LIFTED)
        list(LENGTH SPU_LIFTED SPU_IMAGE_COUNT)
        message(STATUS "Lifted SPU:      ${SPU_IMAGE_COUNT} image(s)")
        # The musttail indirect-branch fast path. Excluded from the runtime
        # library on purpose (see the SDK root CMakeLists): it must be built
        # here, by clang, or the tail call degrades to a plain call and a guest
        # loop that branches indirectly walks the thread stack off its guard
        # page a few thousand iterations in.
        # The images compiled by whole functions (spu_regions.py), for the
        # hooks their lifted code has for it.
        file(GLOB SPU_REGIONS CONFIGURE_DEPENDS "${SPU_DIR}/*/spu_regions.c")
        list(APPEND SPU_SOURCES ${SPU_LIFTED} ${SPU_REGIONS}
             "${PS3RECOMP_DIR}/runtime/spu/spu_dispatch_mt.c"
             "${CMAKE_CURRENT_SOURCE_DIR}/src/patches/spu_hooks.c"     # --native-hook targets
             "${CMAKE_CURRENT_SOURCE_DIR}/src/apu/msdsp_hooks.c"
             "${CMAKE_CURRENT_SOURCE_DIR}/src/apu/mp3_native.c"
             "${CMAKE_CURRENT_SOURCE_DIR}/src/apu/mp3dec.c")
        # Generated beside the lift; each is present only once its generator
        # has been run, so each is included only if it is actually here.
        foreach(gen IN ITEMS spu_workloads.c spu_overlays.c jobmods_register.c taskset_policy_bytes.c)
            if(EXISTS "${SPU_DIR}/${gen}")
                list(APPEND SPU_SOURCES "${SPU_DIR}/${gen}")
            else()
                message(STATUS "  (no ${gen} -- not registered)")
            endif()
        endforeach()
    else()
        message(STATUS "Lifted SPU:      none found in ${SPU_DIR}")
    endif()
endif()

# ---------------------------------------------------------------------------
# libsre's own queue routines, to compare the port's with (off by default)
# ---------------------------------------------------------------------------
# What the title needs of libsre on the PPU side -- the SPURS queue and the
# LFQueue's push -- is written in src/kernel/spurs_queue.cpp and
# src/kernel/spurs_lfqueue.cpp, and a build needs no firmware file. With
# DOD3_FW_LIBSRE=ON it also holds libsre's own routines, which
# tools/gen_libsre.py lifts from a decrypted libsre.prx into the build tree,
# and src/kernel/sre_check.cpp, which runs the two side by side
# (DOD3_LIBSRE_CHECK=1) or the title on libsre's (DOD3_LIBSRE=fw). Such a
# build holds firmware code: the lift is generated, never committed, and the
# packaging scripts refuse the executable.
option(DOD3_FW_LIBSRE "Also build libsre's own queue routines, lifted from LIBSRE_PRX, to compare the port's with" OFF)
set(LIBSRE_PRX "${PS3RECOMP_DIR}/fw_spu/libsre.prx" CACHE FILEPATH
    "Decrypted libsre.prx, for DOD3_FW_LIBSRE")
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.venv/bin/python")
    set(DOD3_PYTHON "${CMAKE_CURRENT_SOURCE_DIR}/.venv/bin/python")
elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.venv/Scripts/python.exe")   # a Windows venv
    set(DOD3_PYTHON "${CMAKE_CURRENT_SOURCE_DIR}/.venv/Scripts/python.exe")
else()
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    set(DOD3_PYTHON "${Python3_EXECUTABLE}")
endif()
set(LIBSRE_LIFTED_CPP "")
set(LIBSRE_SOURCES "")
if(DOD3_FW_LIBSRE)
    if(NOT EXISTS "${LIBSRE_PRX}")
        message(FATAL_ERROR "DOD3_FW_LIBSRE needs a decrypted libsre.prx: ${LIBSRE_PRX} is not there (LIBSRE_PRX)")
    endif()
    set(LIBSRE_LIFTED_CPP "${CMAKE_CURRENT_BINARY_DIR}/gen/libsre_lifted.cpp")
    add_custom_command(
        OUTPUT "${LIBSRE_LIFTED_CPP}"
        COMMAND "${DOD3_PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/gen_libsre.py"
                "${PS3RECOMP_DIR}" "${LIBSRE_PRX}"
                "${CMAKE_CURRENT_BINARY_DIR}/libsre" "${LIBSRE_LIFTED_CPP}"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tools/gen_libsre.py"
                "${LIBSRE_PRX}"
                "${PS3RECOMP_DIR}/tools/ppu_lifter.py"
                "${PS3RECOMP_DIR}/tools/lift_prx.py"
        COMMENT "Lifting libsre's queue routines (DOD3_FW_LIBSRE)")
    # no contraction; clang-cl takes it only as /clang: (a bare one is ignored)
    if(MSVC)
        set_source_files_properties("${LIBSRE_LIFTED_CPP}" PROPERTIES COMPILE_OPTIONS "-w;/clang:-ffp-contract=off")
    else()
        set_source_files_properties("${LIBSRE_LIFTED_CPP}" PROPERTIES COMPILE_OPTIONS "-w;-ffp-contract=off")
    endif()
    set(LIBSRE_SOURCES "${LIBSRE_LIFTED_CPP}" "${CMAKE_CURRENT_SOURCE_DIR}/src/kernel/sre_check.cpp")
    set_property(SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/src/kernel/sre_check.cpp"
                        "${CMAKE_CURRENT_SOURCE_DIR}/src/kernel/spurs_queue.cpp"
                        "${CMAKE_CURRENT_SOURCE_DIR}/src/kernel/spurs_lfqueue.cpp"
                 APPEND PROPERTY COMPILE_DEFINITIONS DOD3_FW_LIBSRE)
    message(STATUS "libsre:          its own queue routines are built in too (DOD3_FW_LIBSRE) -- not a build to release")
endif()

if(WIN32)
    list(APPEND PORT_PLATFORM_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/os/win32/prof.cpp"
                                 "${CMAKE_CURRENT_SOURCE_DIR}/src/os/win32/setup_win.cpp")
elseif(APPLE)
    # What main.cpp needs from AppKit (the data folder, the log file, Option
    # held at launch) and the setup's alert: the counterpart of os/win32/setup_win.cpp.
    list(APPEND PORT_PLATFORM_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/os/macos/setup_mac.mm"
                                 "${CMAKE_CURRENT_SOURCE_DIR}/src/os/macos/prof_mac.cpp")
    set_source_files_properties("${CMAKE_CURRENT_SOURCE_DIR}/src/os/macos/setup_mac.mm"
        PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
elseif(DOD3_LINUX)
    # The data folder, the log file and the setup's start: the counterpart of
    # os/win32/setup_win.cpp and os/macos/setup_mac.mm.
    list(APPEND PORT_PLATFORM_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/os/linux/setup_linux.cpp")
    if(ANDROID)
        list(APPEND PORT_PLATFORM_SOURCES
            "${CMAKE_CURRENT_SOURCE_DIR}/src/os/android/touchpad/touchpad.c"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/os/android/touchpad/touchpad_bridge.cpp"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/os/android/gpu_drivers.cpp"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/os/android/adpf.cpp")
        set_property(SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/src/os/android/touchpad/touchpad_bridge.cpp"
                     APPEND PROPERTY INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui")
    endif()
elseif(DOD3_HOST_CONSOLE)
    # The title's folder and everything in it by its full path, the settings
    # file, the log: the counterpart of the three above, with no window.
    list(APPEND PORT_PLATFORM_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/os/console/setup_console.cpp")
endif()

# The installer (src/install/install.h): the core on every platform; the pages
# (src/ui/wizard.cpp) in Dear ImGui (third_party/imgui, v1.92.9b), in a
# window from one layer per platform (src/ui/ui.h).
set(IMGUI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui")
set(SETUP_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/src/install/install.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/install/source.cpp"   # where its files come from: paths, or a platform's own
    "${CMAKE_CURRENT_SOURCE_DIR}/src/install/scan.cpp"     # the files found in a few folders (the device setup)
    "${CMAKE_CURRENT_SOURCE_DIR}/src/install/pkg.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/install/zip.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/install/crypto.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/install/self.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/install/keys.cpp")
set(IMGUI_SOURCES
    "${IMGUI_DIR}/imgui.cpp"
    "${IMGUI_DIR}/imgui_draw.cpp"
    "${IMGUI_DIR}/imgui_tables.cpp"
    "${IMGUI_DIR}/imgui_widgets.cpp")
if(WIN32)
    list(APPEND IMGUI_SOURCES
        "${IMGUI_DIR}/backends/imgui_impl_win32.cpp"
        "${IMGUI_DIR}/backends/imgui_impl_dx12.cpp")
    # The in-game layer over the Vulkan renderer too (RSX_BACKEND=vulkan:
    # src/ui/overlay_vulkan.cpp), with the Vulkan SDK's headers, which the
    # renderer itself is built with (ps3recomp: $VULKAN_SDK).
    if(DEFINED ENV{VULKAN_SDK})
        file(TO_CMAKE_PATH "$ENV{VULKAN_SDK}/Include" DOD3_VK_INCLUDE)
        if(EXISTS "${DOD3_VK_INCLUDE}/vulkan/vulkan.h")
            list(APPEND IMGUI_SOURCES "${IMGUI_DIR}/backends/imgui_impl_vulkan.cpp")
            set_property(SOURCE "${IMGUI_DIR}/backends/imgui_impl_vulkan.cpp" APPEND PROPERTY
                         COMPILE_DEFINITIONS IMGUI_IMPL_VULKAN_NO_PROTOTYPES)
            set_property(SOURCE "${IMGUI_DIR}/backends/imgui_impl_vulkan.cpp"
                                "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/overlay_vulkan.cpp"
                         APPEND PROPERTY INCLUDE_DIRECTORIES "${DOD3_VK_INCLUDE}")
            set_property(SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/overlay.cpp"
                                "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/overlay_vulkan.cpp"
                         APPEND PROPERTY COMPILE_DEFINITIONS DOD3_VK_HEADERS=1)
        endif()
    endif()
    list(APPEND SETUP_SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/wizard.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/launcher.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/trophies.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/look.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/setup_shared.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/png.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/ui_win.cpp"
        # the game as a folder for a console (the setup's "Prepare for PS5");
        # console_package.cpp's PlayStation 4 targets are package_ps4.cpp's
        "${CMAKE_CURRENT_SOURCE_DIR}/src/install/console_package.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/install/package_ps5.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/install/package_ps4.cpp"
        # the launcher's updates from GitHub (WinHTTP)
        "${CMAKE_CURRENT_SOURCE_DIR}/src/install/update.cpp"
        ${IMGUI_SOURCES})
elseif(APPLE)
    # The Mac's window layer (src/ui/ui_mac.mm): a window with a Metal
    # view, ImGui's OSX and Metal backends (Objective-C++, ARC).
    list(APPEND IMGUI_SOURCES
        "${IMGUI_DIR}/backends/imgui_impl_osx.mm"
        "${IMGUI_DIR}/backends/imgui_impl_metal.mm")
    list(APPEND SETUP_SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/wizard.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/launcher.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/trophies.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/look.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/setup_shared.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/png.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/ui_mac.mm"
        # the in-game layer over the Metal renderer's frames (src/ui/overlay.cpp composes it)
        "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/overlay_metal.mm"
        # the game as a folder for a console (the setup's "Prepare for PS5");
        # console_package.cpp's PlayStation 4 targets are package_ps4.cpp's
        "${CMAKE_CURRENT_SOURCE_DIR}/src/install/console_package.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/install/package_ps5.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/install/package_ps4.cpp"
        # the launcher's updates from GitHub (the system's libcurl; the app bundle replaced)
        "${CMAKE_CURRENT_SOURCE_DIR}/src/install/update.cpp"
        ${IMGUI_SOURCES})
    set_property(SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/ui_mac.mm"
                        "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/overlay_metal.mm"
                        "${IMGUI_DIR}/backends/imgui_impl_osx.mm"
                        "${IMGUI_DIR}/backends/imgui_impl_metal.mm"
                 APPEND PROPERTY COMPILE_OPTIONS "-fobjc-arc")
elseif(DOD3_LINUX)
    # Linux's window layer (src/ui/ui_linux.cpp): an SDL3 window drawn with
    # SDL_Renderer, ImGui's SDL3 and SDL_Renderer3 backends.
    list(APPEND IMGUI_SOURCES
        "${IMGUI_DIR}/backends/imgui_impl_sdl3.cpp"
        "${IMGUI_DIR}/backends/imgui_impl_sdlrenderer3.cpp")
    # the in-game layer over the Vulkan engine's frames (src/ui/overlay_vulkan.cpp),
    # Android's too (the NDK has the headers)
    list(APPEND IMGUI_SOURCES "${IMGUI_DIR}/backends/imgui_impl_vulkan.cpp")
    set_property(SOURCE "${IMGUI_DIR}/backends/imgui_impl_vulkan.cpp" APPEND PROPERTY
                 COMPILE_DEFINITIONS IMGUI_IMPL_VULKAN_NO_PROTOTYPES)
    list(APPEND SETUP_SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/wizard.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/launcher.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/trophies.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/look.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/setup_shared.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/png.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/ui_linux.cpp"
        # the game as a folder for a console (the setup's "Prepare for PS5");
        # console_package.cpp's PlayStation 4 targets are package_ps4.cpp's
        "${CMAKE_CURRENT_SOURCE_DIR}/src/install/console_package.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/install/package_ps5.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/install/package_ps4.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/install/update.cpp"
        ${IMGUI_SOURCES})
    if(NOT ANDROID)
        # Linux's release .tar.gz read through zlib
        list(APPEND SETUP_SOURCES
            "${CMAKE_CURRENT_SOURCE_DIR}/src/install/targz.cpp")
    endif()
elseif(DOD3_HOST_CONSOLE)
    # A console's launcher (src/ui/ui_console.cpp): the launcher's pages on
    # the console's display, through ImGui's Vulkan backend, with the pad.
    # The desktop's installer pages are not built (no file pickers there).
    # The same backend draws the in-game layer over the game's frames there
    # (src/ui/overlay_vulkan.cpp).
    list(APPEND IMGUI_SOURCES "${IMGUI_DIR}/backends/imgui_impl_vulkan.cpp")
    list(APPEND SETUP_SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/launcher.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/trophies.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/look.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/setup_shared.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/png.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/ui_console.cpp"
        ${IMGUI_SOURCES})
    set_property(SOURCE "${IMGUI_DIR}/backends/imgui_impl_vulkan.cpp" APPEND PROPERTY
                 COMPILE_DEFINITIONS IMGUI_IMPL_VULKAN_NO_PROTOTYPES)
    # ImGui's own "open in the system's shell" starts a program (fork and
    # exec), which a console has nothing of: no module of a PlayStation 5
    # exports fork, and its link refuses the import. Nothing here opens a link
    # on a console.
    set_property(SOURCE "${IMGUI_DIR}/imgui.cpp" APPEND PROPERTY
                 COMPILE_DEFINITIONS IMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS)
    # The driver's Vulkan headers, where they are not in a folder the compiler
    # looks in by itself: named again, /usr/include comes before the C++
    # library's headers, which then do not find the C library's.
    if(PS3RECOMP_VULKAN_INCLUDE_DIR AND
       NOT PS3RECOMP_VULKAN_INCLUDE_DIR IN_LIST CMAKE_CXX_IMPLICIT_INCLUDE_DIRECTORIES)
        set_property(SOURCE "${IMGUI_DIR}/backends/imgui_impl_vulkan.cpp"
                            "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/ui_console.cpp"
                            "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/overlay_vulkan.cpp"
                     APPEND PROPERTY INCLUDE_DIRECTORIES "${PS3RECOMP_VULKAN_INCLUDE_DIR}")
    endif()
endif()
# The device setup (src/ui/device_setup.cpp): the setup of anything with a pad
# or a touch screen and no file dialog, on every platform that has the
# launcher's window. Its platform side (src/install/device.h) is one file a
# build: the desktop systems' here, Android's (its document picker, through
# the app's activity) in src/os/android/device_android.cpp, a console's in
# src/os/console/setup_console.cpp.
if(WIN32 OR APPLE OR DOD3_LINUX OR DOD3_HOST_CONSOLE)
    list(APPEND SETUP_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/device_setup.cpp")
    if(ANDROID)
        list(APPEND SETUP_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/os/android/device_android.cpp")
    elseif(NOT DOD3_HOST_CONSOLE)
        list(APPEND SETUP_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/os/device_desktop.cpp")
    endif()
    # the "Preparing shaders" bar, which each platform's in-game layer draws
    # (src/ui/warmup_bar.h); the keyboard's Escape skips it (src/input/kbm.cpp)
    list(APPEND SETUP_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/warmup_bar.cpp")
endif()
# The retail PKG key, read from the submodule's tools/pkg_extract.py
# (PS3_GPKG_KEY) into a header in the build tree: this repository carries no
# copy, and the key stays off the compile command lines and build logs.
set(_pkg_py "${PS3RECOMP_DIR}/tools/pkg_extract.py")
file(STRINGS "${_pkg_py}" _pkgkey_line REGEX "^PS3_GPKG_KEY *= *bytes\\.fromhex")
string(REGEX MATCH "\"([0-9a-fA-F][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F])\"" _m "${_pkgkey_line}")
if(NOT CMAKE_MATCH_1)
    message(FATAL_ERROR "${_pkg_py}: no PS3_GPKG_KEY -- the installer reads the retail PKG key from there")
endif()
string(REGEX REPLACE "([0-9a-fA-F][0-9a-fA-F])" "0x\\1," _pkgkey_c "${CMAKE_MATCH_1}")
file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/gen/ps3recomp_pkg_key.h" CONTENT
"/* Generated from ps3recomp/tools/pkg_extract.py (PS3_GPKG_KEY); not in git. */
static const unsigned char k_ps3recomp_pkg_key[16] = {${_pkgkey_c}};
")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_pkg_py}")
set_property(SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/src/install/pkg.cpp" APPEND PROPERTY INCLUDE_DIRECTORIES "${CMAKE_BINARY_DIR}/gen")
set_property(SOURCE ${SETUP_SOURCES} APPEND PROPERTY INCLUDE_DIRECTORIES "${IMGUI_DIR}")
# third-party code: its warnings are not ours to act on
set_property(SOURCE ${IMGUI_SOURCES} APPEND PROPERTY COMPILE_OPTIONS "-w")
if(WIN32 OR APPLE OR DOD3_LINUX OR DOD3_HOST_CONSOLE)
    # the key art's PNG decoder: stb_image, the copy in the runtime's codec
    # library, compiled privately (src/ui/png.cpp)
    set_property(SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/png.cpp" APPEND PROPERTY
                 INCLUDE_DIRECTORIES "${PS3RECOMP_DIR}/libs/codec")
    set_property(SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/png.cpp" APPEND PROPERTY COMPILE_OPTIONS "-w")
    # the launcher's and the installer's typeface, Inter 4.1 (SIL Open Font License 1.1,
    # third_party/fonts/inter), as arrays in gen/launcher_fonts.h
    set(_font_h "/* Generated from third_party/fonts/inter by CMakeLists.txt. */\n")
    foreach(_font Inter-Regular Inter-Medium Inter-SemiBold InterDisplay-Bold)
        set(_ttf "${CMAKE_CURRENT_SOURCE_DIR}/third_party/fonts/inter/${_font}.ttf")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_ttf}")
        file(READ "${_ttf}" _hex HEX)
        string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," _bytes "${_hex}")
        string(MAKE_C_IDENTIFIER "${_font}" _id)
        string(APPEND _font_h "static const unsigned char kFont_${_id}[] = {${_bytes}};\n")
    endforeach()
    file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/gen/launcher_fonts.h" CONTENT "${_font_h}" @ONLY)
endif()
# The launcher's and the setup's translations (src/lang.h): each lang/<code>.po,
# as an array in gen/launcher_langs.h. A file of the same name in a lang folder
# beside the executable is read instead.
file(GLOB _lang_files CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/lang/*.po")
list(SORT _lang_files)
set(_lang_h "/* Generated from lang/*.po by CMakeLists.txt. */\n#include <stddef.h>\n")
set(_lang_rows "")
foreach(_po ${_lang_files})
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_po}")
    get_filename_component(_code "${_po}" NAME_WE)
    file(READ "${_po}" _hex HEX)
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," _bytes "${_hex}")
    string(MAKE_C_IDENTIFIER "${_code}" _id)
    string(APPEND _lang_h "static const unsigned char kLang_${_id}[] = {${_bytes}};\n")
    string(APPEND _lang_rows "    { \"${_code}\", kLang_${_id}, sizeof kLang_${_id} },\n")
endforeach()
string(APPEND _lang_h "static const struct {\n    const char* code;\n    const unsigned char* data;\n    size_t size;\n"
                      "} kLangFiles[] = {\n${_lang_rows}    { 0, 0, 0 },\n};\n")
file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/gen/launcher_langs.h" CONTENT "${_lang_h}" @ONLY)

# The port's own sources, on every platform, one list per module under src/
# (the SPU-side ones -- src/patches/spu_hooks.c and src/apu -- are in
# SPU_SOURCES, with the lifted SPU code's options).
set(PORT_CPU_SOURCES                 # the lifted code's glue
    src/cpu/hot.cpp)
set(PORT_INPUT_SOURCES               # the camera's stick; the keyboard and mouse as the pad; the free camera;
    src/input/camera.cpp             # the mouse in the menus
    src/input/freecam.cpp
    src/input/kbm.cpp
    src/input/menu_mouse.cpp)
set(PORT_PHOTOMODE_SOURCES           # the photo mode (F6): post-processing, pose, face
    src/photomode/photomode.cpp
    src/photomode/postfx.cpp
    src/photomode/pose.cpp
    src/photomode/face.cpp
    src/photomode/facefx_reader.cpp) # the face poses, from the player's own game files
set(PORT_KERNEL_SOURCES              # the port's own HLE
    src/kernel/hle.cpp
    src/kernel/spurs_lfqueue.cpp
    src/kernel/spurs_queue.cpp
    src/kernel/dlc.cpp
    src/kernel/mods.cpp              # mods' files and the DLC chapters' voices, through the VFS's hook
    src/kernel/achievements.cpp)     # RecompLauncher's achievements (third_party/rl_achievements)
set(PORT_PATCH_SOURCES               # native replacements of the game's own code
    src/patches/edgezlib.cpp
    src/patches/gc.cpp
    src/patches/gc_native.cpp
    src/patches/load_idle.cpp        # the async loader in the frame limiter's sleep
    src/patches/archive_native.cpp   # the package loader's reads (FArchiveAsync::Serialize)
    src/patches/collision_native.cpp # generated by tools/lift_native.py
    src/patches/menu_patch.cpp
    src/patches/script_package.cpp   # ... the script package in memory: the menu patch's functions put into it
    src/patches/prompts.cpp          # the button prompts in the pad's own glyphs
    src/patches/hud_aspect.cpp       # the HUD in a view wider or narrower than 16:9
    src/patches/song_autoplay.cpp    # branch D's final song played for you (DOD3_SONG_AUTOPLAY)
    src/patches/song_prompts.cpp     # ... and its notes on a lane, on each note's time (DOD3_SONG_PROMPTS)
    src/patches/cheats.cpp           # the launcher's Cheats tab (DOD3_CHEAT_*)
    src/patches/dragon_cursor.cpp    # the mouse moves the dragon's shooting cursor
    src/patches/pawn_step.cpp        # gravity in a part step, weighted as its move is (jumps above 60 fps)
    src/patches/projectile_expiry.cpp # a projectile past its range ends above 100 fps too (the dragon's volley)
    src/patches/gauge_drain.cpp      # the Intoner gauge runs down at the same speed at any frame rate
    src/patches/camera_push.cpp      # the push away from a boxed-in camera, the same at any frame rate
    src/patches/text_reveal.cpp      # text uncovered a letter at a time, at the same speed at any frame rate
    src/patches/sysset.cpp)
set(PORT_UI_SOURCES                  # the in-game settings pages
    src/ui/settings_menu.cpp
    src/ui/overlay.cpp               # the in-game layer (ImGui over the frames, every renderer): the trophy pop-ups
    src/ui/overlay_vulkan.cpp        # ... over the Vulkan engine (Windows' RSX_BACKEND=vulkan, Linux, Android, the consoles)
    src/ui/photomode_ui.cpp          # ... and the photo mode's panel (mouse or pad)
    src/ui/ini.cpp)                  # dod3.ini, edited in place (the pages' and the launcher's)
set_property(SOURCE src/ui/overlay.cpp src/ui/overlay_vulkan.cpp src/ui/photomode_ui.cpp APPEND PROPERTY INCLUDE_DIRECTORIES
             "${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui")
set_property(SOURCE src/ui/overlay_vulkan.cpp APPEND PROPERTY COMPILE_DEFINITIONS IMGUI_IMPL_VULKAN_NO_PROTOTYPES)
# the trophies (trophy_pack.h, trophy_host.h): only for the
# files that read them, so the lifted code's command lines stay as they are
set_property(SOURCE src/ui/overlay.cpp src/ui/launcher.cpp src/ui/trophies.cpp src/kernel/achievements.cpp
             APPEND PROPERTY INCLUDE_DIRECTORIES "${PS3RECOMP_DIR}/libs/network")
# the game's message dialogs (msgdialog_host.h), which the in-game layer draws
set_property(SOURCE src/ui/overlay.cpp APPEND PROPERTY INCLUDE_DIRECTORIES "${PS3RECOMP_DIR}/libs/system")
if(MSVC)   # the pages' Spanish text is UTF-8 in the source (clang reads it so anyway)
    set_property(SOURCE src/ui/settings_menu.cpp APPEND PROPERTY COMPILE_OPTIONS "/utf-8")
endif()
set(PORT_SOURCES
    src/main.cpp
    src/util.cpp
    src/lang.cpp                     # the launcher's and the setup's text in the player's language
    src/install/iso.cpp              # the disc reader, which the game uses too
    ${PORT_CPU_SOURCES}
    ${PORT_INPUT_SOURCES}
    ${PORT_PHOTOMODE_SOURCES}
    ${PORT_KERNEL_SOURCES}
    ${PORT_PATCH_SOURCES}
    ${PORT_UI_SOURCES}
)

set(DOD3_ALL_SOURCES
    ${PORT_SOURCES}
    ${PORT_PLATFORM_SOURCES}
    ${SETUP_SOURCES}
    ${LIBSRE_SOURCES}
    ${PS3RECOMP_SCAFFOLD}
    ${HLE_NID_TABLE}
    ${RECOMP_SOURCES}
    ${SPU_SOURCES}
)
# A PlayStation 5 title is not linked by CMake: the console's own recipe links
# the objects with the runtime, the Vulkan driver and its start-up code, and
# makes the title's folder (tools/package_ps5.sh). The objects are built here
# and listed, one a line, in <build>/dod3.objects. Objects and not an archive:
# the lifted SPU images and the job modules register themselves from
# constructors nothing else refers to, which a linker leaves in an archive.
# DOD3_TITLE_OBJECTS is that choice: on for the PlayStation 5, off where the
# toolchain links a program (the Linux stand-in, and any console that does).
set(_dod3_title_objects OFF)
if(PS3RECOMP_CONSOLE STREQUAL "ps5")
    set(_dod3_title_objects ON)
endif()
option(DOD3_TITLE_OBJECTS "Build the game's objects and list them, for a console title linked by a recipe of its own"
       ${_dod3_title_objects})
if(DOD3_HOST_CONSOLE AND DOD3_TITLE_OBJECTS)
    add_library(${PROJECT_NAME} OBJECT ${DOD3_ALL_SOURCES})
    file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/dod3.objects"
         CONTENT "$<JOIN:$<TARGET_OBJECTS:${PROJECT_NAME}>,\n>\n")
    set(DOD3_LINKS_PROGRAM OFF)
elseif(ANDROID)
    # An app's code is a library its activity loads: SDL's loads libmain.so
    # and calls SDL_main (main() under SDL_main.h) on a thread of its own.
    add_library(${PROJECT_NAME} SHARED ${DOD3_ALL_SOURCES})
    set_target_properties(${PROJECT_NAME} PROPERTIES OUTPUT_NAME main)
    set(DOD3_LINKS_PROGRAM ON)
else()
    add_executable(${PROJECT_NAME} ${DOD3_ALL_SOURCES})
    set(DOD3_LINKS_PROGRAM ON)
endif()
# The PlayStation 4 title: linked here, by ps4-kit's recipe, with the runtime
# and the Vulkan driver; eboot.bin beside it (<build>/dod3_eboot/eboot.bin),
# and dod3_pkg makes a package of the program alone. The program is a few
# hundred MB, which is what BIG_IMAGE is for (ps3recomp/tools/ps4/title).
# On the console it reads the game from its package (/app0) and writes to
# /data/dod3, the name main.cpp gives the runtime.
if(PS3RECOMP_CONSOLE STREQUAL "ps4")
    set(DOD3_PS4_TITLE_ID "DRAK30001" CACHE STRING "The PlayStation 4 title id (four capitals, five digits)")
    set(DOD3_PS4_VERSION "00.01" CACHE STRING "The PlayStation 4 package's version (XX.YY)")
    set(DOD3_PS4_ICON "" CACHE FILEPATH "The home-screen icon, a 512x512 PNG (tools/ps4_icon.py draws the port's)")
    # The program's image is loaded into the title's flexible memory (on a
    # PlayStation 5 it left too little for the display to open: docs/CONSOLES.md).
    set(DOD3_PS4_FLEXIBLE_MB "" CACHE STRING "The title's flexible memory in MiB, asked for in the program (empty: the system's default)")
    include("${PS3RECOMP_DIR}/tools/ps4/title/ps4-title.cmake")
    set(_dod3_ps4_icon)
    if(DOD3_PS4_ICON)
        set(_dod3_ps4_icon ICON "${DOD3_PS4_ICON}")
    endif()
    set(_dod3_ps4_flexible)
    if(DOD3_PS4_FLEXIBLE_MB)
        set(_dod3_ps4_flexible FLEXIBLE_MB "${DOD3_PS4_FLEXIBLE_MB}")
    endif()
    ps3recomp_ps4_title(${PROJECT_NAME} TITLE_ID ${DOD3_PS4_TITLE_ID} NAME "Drakengard 3 Recompiled"
                        VERSION ${DOD3_PS4_VERSION} DATA_NAME dod3 BIG_IMAGE ${_dod3_ps4_icon} ${_dod3_ps4_flexible})
endif()

# A console title with the game in it, as one file (src/install/console_package.h,
# docs/CONSOLES.md): a program of its own, on the computer that has the game
# installed. Not part of the default build:
#   cmake --build <dir> --target dod3_console_package
if(NOT DOD3_HOST_CONSOLE)
    add_executable(dod3_console_package EXCLUDE_FROM_ALL
        src/install/console_package_main.cpp
        src/install/console_package.cpp
        src/install/package_ps5.cpp
        src/install/package_ps4.cpp)
endif()

# The lifted SPU sources use bare #include "spu_context.h". Scope that include
# directory (and their flags) to those TUs alone: adding it to the whole target
# changes the compile command of every lifted PPU TU, and those are large enough
# that the needless rebuild is measured in tens of minutes.
#   SPU_USE_DISPATCH_MT -- route SPU_IB_DISPATCH through the musttail path.
#   -O2                 -- the target-wide -O1 exists for the huge PPU TUs; the
#                          SPU sources are small and decode-hot, so they get
#                          full optimization. The last -O on the line wins.
# (DOD3_NOAVX2, the NoAVX2 build, is decided above, before the runtime.)
if(SPU_SOURCES)
    set_source_files_properties(${SPU_SOURCES} PROPERTIES
        INCLUDE_DIRECTORIES "${PS3RECOMP_DIR}/runtime/spu"
        COMPILE_DEFINITIONS SPU_USE_DISPATCH_MT)
    if(NOT MSVC OR CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        # x86: SSE4.1 for spu_helpers.h's pshufb shuffle (without __SSSE3__ it
        # is a 16-iteration byte loop, 30% of the audio mixer's time on
        # Windows) and FMA so the lifted fmaf() is one instruction rather than
        # a libm call (another 10%). Every x86-64-v3 processor has both; the
        # NoAVX2 build (above) keeps SSE4.1 alone, and so does the
        # PlayStation 4's (Jaguar: SSE4.1, no FMA), where an FMA instruction
        # is an illegal one.
        # With clang-cl, the build for AVX2 processors: the lifted code's whole
        # level (DOD3_X86_LEVEL), which also brings spu_helpers.h's AVX2 forms
        # (the float operations four lanes in one f64x4, the per-lane shifts),
        # and no contraction, by name: clang-cl ignores a bare
        # -ffp-contract=off and fuses a*b+c wherever it has FMA. No lifted SPU
        # unit had a multiply-add to fuse (clang-cl 22's front end on the 0.8.1
        # build: none in the 58 SPU sources but src/apu/mp3dec.c's seven and
        # mp3_native.c's check mode's two). The port's own MP3 decoder keeps
        # its options of before, -msse4.1 -mfma with clang-cl's contraction,
        # so that its output stays what it was, those multiply-adds fused.
        set(_dod3_mp3_sources "${CMAKE_CURRENT_SOURCE_DIR}/src/apu/mp3dec.c"
                              "${CMAKE_CURRENT_SOURCE_DIR}/src/apu/mp3_native.c")
        if(PS3RECOMP_CONSOLE STREQUAL "ps4")
            set_source_files_properties(${SPU_SOURCES} PROPERTIES COMPILE_OPTIONS "-O2;-msse4.1")
        elseif(DOD3_NOAVX2)
            if(DOD3_X86_LEVEL)
                set_source_files_properties(${SPU_SOURCES} PROPERTIES COMPILE_OPTIONS "-O2;-march=${DOD3_X86_LEVEL};-msse4.1")
            else()
                set_source_files_properties(${SPU_SOURCES} PROPERTIES COMPILE_OPTIONS "-O2;-msse4.1")
            endif()
        elseif(MSVC AND DOD3_X86_LEVEL AND CMAKE_SYSTEM_PROCESSOR MATCHES "AMD64|x86_64")
            set_source_files_properties(${SPU_SOURCES} PROPERTIES COMPILE_OPTIONS
                "-O2;-march=${DOD3_X86_LEVEL};/clang:-ffp-contract=off")
            set_source_files_properties(${_dod3_mp3_sources} PROPERTIES COMPILE_OPTIONS "-O2;-msse4.1;-mfma")
        elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "AMD64|x86_64")
            set_source_files_properties(${SPU_SOURCES} PROPERTIES COMPILE_OPTIONS "-O2;-msse4.1;-mfma")
        elseif(ANDROID)
            set_source_files_properties(${SPU_SOURCES} PROPERTIES COMPILE_OPTIONS "-O2;-g0;-fno-stack-protector")
        elseif(CMAKE_C_COMPILER_ID STREQUAL "GNU")
            # GCC on ARM64 (the Switch): the helpers fuse a multiply and an
            # add only where the SPU does (vfmaq_f32 for fma); GCC's default
            # would fuse a separate fm and fa into one and round once where
            # the SPU rounds twice.
            set_source_files_properties(${SPU_SOURCES} PROPERTIES COMPILE_OPTIONS "-O2;-ffp-contract=off")
            # The DSP plugin's loops change the rounding mode (FPCR) as the
            # SPU regions do: nothing folded or moved across the change.
            set_property(SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/src/apu/msdsp_hooks.c" APPEND PROPERTY COMPILE_OPTIONS "-frounding-math")
        else()
            set_source_files_properties(${SPU_SOURCES} PROPERTIES COMPILE_OPTIONS "-O2")
        endif()
        # The compiled functions run with the rounding mode changed: with
        # -frounding-math nothing is folded or moved across the change. They
        # ask the processor for AVX2 and FMA before they run. On arm64 (Apple,
        # Android, the Switch) they are built in NEON (spu_region_neon.h,
        # SPU_REGIONS_NEON): FPCR's rounding toward zero and flush to zero for
        # MXCSR's. Not in the Switch emulator's build (its SPU helpers are
        # plain C); PS3_SPU_REGIONS=0 turns them off in a run.
        # The NoAVX2 build and the PlayStation 4 (Jaguar: neither AVX2 nor FMA,
        # and a program of it must hold no such instruction at all) build them
        # as the stubs spu_region.h has for that case: each hook says no and
        # the lifted code runs.
        if(SPU_REGIONS AND (DOD3_NOAVX2 OR PS3RECOMP_CONSOLE STREQUAL "ps4"))
            set_source_files_properties(${SPU_REGIONS} PROPERTIES
                COMPILE_DEFINITIONS "SPU_USE_DISPATCH_MT;PS3RECOMP_NO_SPU_REGIONS")
        elseif(SPU_REGIONS AND CMAKE_SYSTEM_PROCESSOR MATCHES "AMD64|x86_64")
            if(MSVC)
                set_source_files_properties(${SPU_REGIONS} PROPERTIES COMPILE_OPTIONS "-O2;-mavx2;-mfma;/clang:-frounding-math;/clang:-ffp-contract=off")
            else()
                set_source_files_properties(${SPU_REGIONS} PROPERTIES COMPILE_OPTIONS "-O2;-mavx2;-mfma;-frounding-math;-ffp-contract=off")
            endif()
        elseif(SPU_REGIONS AND ANDROID AND CMAKE_SYSTEM_PROCESSOR MATCHES "arm64|aarch64")
            # -g0 as for the other SPU sources: the NDK's -g on generated code
            # runs the build out of memory.
            set_source_files_properties(${SPU_REGIONS} PROPERTIES COMPILE_OPTIONS
                "-O2;-g0;-fno-stack-protector;-frounding-math;-ffp-contract=off")
            set_property(SOURCE ${SPU_REGIONS} APPEND PROPERTY COMPILE_DEFINITIONS SPU_REGIONS_NEON)
        elseif(SPU_REGIONS AND APPLE AND CMAKE_SYSTEM_PROCESSOR MATCHES "arm64|aarch64")
            set_source_files_properties(${SPU_REGIONS} PROPERTIES COMPILE_OPTIONS "-O2;-frounding-math;-ffp-contract=off")
            set_property(SOURCE ${SPU_REGIONS} APPEND PROPERTY COMPILE_DEFINITIONS SPU_REGIONS_NEON)
        elseif(SPU_REGIONS AND PS3RECOMP_CONSOLE STREQUAL "switch" AND NOT DOD3_SWITCH_EMULATOR)
            set_source_files_properties(${SPU_REGIONS} PROPERTIES COMPILE_OPTIONS "-O2;-frounding-math;-ffp-contract=off")
            set_property(SOURCE ${SPU_REGIONS} APPEND PROPERTY COMPILE_DEFINITIONS SPU_REGIONS_NEON)
        endif()
    endif()
endif()

# The port's sources include one another by module path ("install/pkg.h",
# "cpu/eboot.h"): src/ is their include root. Scoped to them, as the SPU
# include directory is above, so the lifted TUs' compile commands stay as
# they are.
set_property(SOURCE ${PORT_SOURCES} ${PORT_PLATFORM_SOURCES} ${SETUP_SOURCES}
             "${CMAKE_CURRENT_SOURCE_DIR}/src/patches/spu_hooks.c"
             "${CMAKE_CURRENT_SOURCE_DIR}/src/apu/msdsp_hooks.c"
             "${CMAKE_CURRENT_SOURCE_DIR}/src/apu/mp3_native.c"
             "${CMAKE_CURRENT_SOURCE_DIR}/src/apu/mp3dec.c"
             APPEND PROPERTY INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/src")

# /Z7 on everything but the lifted PPU TUs, /DEBUG at link. The lifted code
# is named through its function table instead (src/os/win32/prof.cpp), so the PDB
# stays a few tens of MB and the link fast.
if(WIN32 AND DOD3_SYMBOLS)
    set_source_files_properties(${PORT_SOURCES} ${PORT_PLATFORM_SOURCES} ${PS3RECOMP_SCAFFOLD} ${HLE_NID_TABLE}
        PROPERTIES COMPILE_OPTIONS "/Z7")
    # These already carry options (set above); append rather than replace.
    set_property(SOURCE ${SPU_SOURCES} ${LIBSRE_SOURCES} ${SETUP_SOURCES} APPEND PROPERTY COMPILE_OPTIONS "/Z7")
    target_link_options(${PROJECT_NAME} PRIVATE /DEBUG /OPT:REF /OPT:ICF)
endif()

# The player's settings file goes beside the executable once; a copy the
# player has edited is never overwritten (so a change to the repository's
# dod3.ini reaches an existing build folder only by hand).
if(NOT EXISTS "${CMAKE_BINARY_DIR}/dod3.ini")
    file(COPY "${CMAKE_CURRENT_SOURCE_DIR}/dod3.ini" DESTINATION "${CMAKE_BINARY_DIR}")
endif()

# The port's version as a header (gen/app_version.h), for the installer,
# main.cpp's banner and app.rc's version block. DOD3_VERSION_STRING is the
# version the updater compares; DOD3_VERSION_SHOWN is what people see, with
# the kind of build (NoAVX2) after it; DOD3_UPDATE_ASSET is how the name of
# this kind's download ends (install/update.h: Windows', the Mac's and
# Linux's, as tools/package_*.sh name them).
if(APPLE)
    set(_dod3_shown "${DOD3_VERSION_LABEL}")
    set(_dod3_asset "-macos-arm64.zip")
elseif(ANDROID)
    set(_dod3_shown "${DOD3_VERSION_LABEL}")
    set(_dod3_asset "-android-arm64.apk")
elseif(DOD3_LINUX AND NOT ANDROID AND DOD3_NOAVX2)
    set(_dod3_shown "${DOD3_VERSION_LABEL} (NoAVX2)")
    set(_dod3_asset "-linux-${CMAKE_SYSTEM_PROCESSOR}-NoAVX2.tar.gz")
elseif(DOD3_LINUX AND NOT ANDROID)
    set(_dod3_shown "${DOD3_VERSION_LABEL}")
    set(_dod3_asset "-linux-${CMAKE_SYSTEM_PROCESSOR}.tar.gz")
elseif(DOD3_NOAVX2)
    set(_dod3_shown "${DOD3_VERSION_LABEL} (NoAVX2)")
    set(_dod3_asset "-win64-NoAVX2.zip")
else()
    set(_dod3_shown "${DOD3_VERSION_LABEL}")
    set(_dod3_asset "-win64.zip")
endif()
file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/gen/app_version.h" CONTENT
"/* Generated from CMakeLists.txt: the port's own version. */
#define DOD3_VER_MAJOR ${PROJECT_VERSION_MAJOR}
#define DOD3_VER_MINOR ${PROJECT_VERSION_MINOR}
#define DOD3_VER_PATCH ${PROJECT_VERSION_PATCH}
#define DOD3_VERSION_STRING \"${DOD3_VERSION_LABEL}\"
#define DOD3_VERSION_SHOWN \"${_dod3_shown}\"
#define DOD3_UPDATE_ASSET \"${_dod3_asset}\"
")
target_include_directories(${PROJECT_NAME} PRIVATE "${CMAKE_BINARY_DIR}/gen")

# The button-prompt atlases (src/res/prompts, drawn by tools/prompt_atlas.py)
# as arrays in gen/prompts_data.h, for src/patches/prompts.cpp: the pads',
# the sheet of key caps the keyboard's is made from, and each set's sheet of
# the prompts that are words (words_*, drawn by tools/prompt_words.py).
set(_prompt_h "/* Generated from src/res/prompts by CMakeLists.txt. */\n")
set(_prompt_sets ps4 ps5 xbox switch keys words_ps words_xbox words_switch words_keys)
foreach(_set IN LISTS _prompt_sets)
    set(_png "${CMAKE_CURRENT_SOURCE_DIR}/src/res/prompts/${_set}.png")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_png}")
    file(READ "${_png}" _hex HEX)
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," _bytes "${_hex}")
    string(APPEND _prompt_h "static const unsigned char kPromptPng_${_set}[] = {${_bytes}};\n")
endforeach()
file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/gen/prompts_data.h" CONTENT "${_prompt_h}" @ONLY)

# The menus' mouse pointer at its sizes (src/res/cursor.png, drawn by
# tools/make_cursor.py) as an array in gen/cursor_data.h, for
# src/input/menu_mouse.cpp.
set(_cursor_png "${CMAKE_CURRENT_SOURCE_DIR}/src/res/cursor.png")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_cursor_png}")
file(READ "${_cursor_png}" _hex HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," _bytes "${_hex}")
file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/gen/cursor_data.h"
     CONTENT "/* Generated from src/res/cursor.png by CMakeLists.txt. */\nstatic const unsigned char kCursorPng[] = {${_bytes}};\n"
     @ONLY)

# app.rc carries the icon and the version block, and needs a resource
# compiler. Listing it as a source on a host that has none is not a link
# error, it is a "no rule to make" for a file nothing can consume.
if(WIN32 AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src/res/app.rc")
    set_source_files_properties("${CMAKE_CURRENT_SOURCE_DIR}/src/res/app.rc"
        PROPERTIES INCLUDE_DIRECTORIES "${CMAKE_BINARY_DIR}/gen;${CMAKE_CURRENT_SOURCE_DIR}/src/res")
    target_sources(${PROJECT_NAME} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/res/app.rc")
endif()

target_compile_definitions(${PROJECT_NAME} PRIVATE DOD3_EBOOT=${DOD3_EBOOT})
# A build with NVIDIA's DLSS SDK (ps3recomp's PS3RECOMP_DLSS_SDK, see
# docs/BUILDING.md): the launcher offers DLSS and its Credits name it.
if(PS3RECOMP_DLSS_SDK)
    target_compile_definitions(${PROJECT_NAME} PRIVATE DOD3_DLSS=1)
endif()
# And with NVIDIA's Streamline headers (ps3recomp's PS3RECOMP_STREAMLINE_SDK):
# the shared settings list offers DLSS Frame Generation and Reflex.
if(PS3RECOMP_STREAMLINE_SDK)
    set_property(SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/settings_menu.cpp"
                 APPEND PROPERTY COMPILE_DEFINITIONS DOD3_STREAMLINE=1)
endif()
message(STATUS "EBOOT:           BLUS31197 ${DOD3_EBOOT}")

target_include_directories(${PROJECT_NAME} PRIVATE
    "${RECOMP_DIR}"                            # the generated ppu_recomp.h
    "${PS3RECOMP_DIR}/include"
    "${PS3RECOMP_DIR}/runtime/ppu"
    "${PS3RECOMP_DIR}/runtime/spu"
    "${PS3RECOMP_DIR}/runtime/memory"
    "${PS3RECOMP_DIR}/runtime/syscalls"
    "${PS3RECOMP_DIR}/runtime/platform"        # win32_compat.h and friends
    "${PS3RECOMP_DIR}/libs/video"
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

target_link_libraries(${PROJECT_NAME} PRIVATE
    ps3recomp_runtime
)
# Recomp Achievements (third_party/rl_achievements: its own licence, with
# rcheevos and cJSON under MIT), for RecompLauncher's achievements
# (src/kernel/achievements.cpp). Built here rather than with the SDK's own
# CMakeLists, so its include folder reaches that one file and not the whole
# target: the lifted code's command lines stay as they are. Windows, macOS,
# Linux and Android, where RecompLauncher runs the game; not on a console.
if(WIN32 OR APPLE OR DOD3_LINUX)
    set(RL_ACH_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/rl_achievements/sdk")
    file(GLOB _rl_ach_rc "${RL_ACH_DIR}/third_party/rcheevos/src/runtime/*.c"
                         "${RL_ACH_DIR}/third_party/rcheevos/src/util/*.c")
    add_library(rl_achievements STATIC
        "${RL_ACH_DIR}/src/rl_achievements.c"
        "${RL_ACH_DIR}/third_party/cjson/cJSON.c"
        ${_rl_ach_rc})
    target_include_directories(rl_achievements PRIVATE
        "${RL_ACH_DIR}/include"
        "${RL_ACH_DIR}/third_party/rcheevos/include"
        "${RL_ACH_DIR}/third_party/rcheevos/src"
        "${RL_ACH_DIR}/third_party/cjson")
    target_compile_definitions(rl_achievements PRIVATE RC_DISABLE_LUA _CRT_SECURE_NO_WARNINGS)
    target_compile_options(rl_achievements PRIVATE -w)   # third-party code: its warnings are not ours to act on
    if(NOT WIN32)
        find_package(Threads REQUIRED)
        target_link_libraries(rl_achievements PRIVATE Threads::Threads m)
    endif()
    target_link_libraries(${PROJECT_NAME} PRIVATE rl_achievements)
    set_property(SOURCE src/kernel/achievements.cpp APPEND PROPERTY INCLUDE_DIRECTORIES "${RL_ACH_DIR}/include")
    set_property(SOURCE src/kernel/achievements.cpp APPEND PROPERTY COMPILE_DEFINITIONS DOD3_RL_ACHIEVEMENTS=1)
    if(ANDROID)
        # gpu_drivers.cpp reads meta.json and GitHub's answers with cJSON (MIT),
        # built into rl_achievements.
        set_property(SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/src/os/android/gpu_drivers.cpp"
                     APPEND PROPERTY INCLUDE_DIRECTORIES "${RL_ACH_DIR}/third_party/cjson")
    endif()
endif()
# The installer's window on the Mac (src/ui/ui_mac.mm): MetalKit's view,
# pads for ImGui through GameController, file types for the open panels.
if(APPLE)
    target_link_libraries(${PROJECT_NAME} PRIVATE
        "-framework MetalKit" "-framework GameController" "-framework UniformTypeIdentifiers"
        curl)   # the launcher's updates (src/install/update.cpp): the system's libcurl
endif()
# Linux: SDL3 for the setup's window (the runtime links its own use of it
# privately; the same library, static with DOD3_SDL3_STATIC), and the threads
# and dlopen the runtime's backends use.
if(DOD3_LINUX)
    find_package(SDL3 CONFIG QUIET)
    if(NOT SDL3_FOUND)
        message(FATAL_ERROR "Linux: SDL3 was not found (its CMake package, SDL3Config.cmake). Debian 13 / "
                            "Ubuntu 25.04 and newer: apt install libsdl3-dev; elsewhere build SDL3 and pass "
                            "-DCMAKE_PREFIX_PATH=<its prefix> (docs/BUILDING.md).")
    endif()
    if(DOD3_SDL3_STATIC)
        if(NOT TARGET SDL3::SDL3-static)
            message(FATAL_ERROR "DOD3_SDL3_STATIC=ON: the SDL3 found (${SDL3_DIR}) has no static library "
                                "(SDL3::SDL3-static); build SDL3 with -DSDL_STATIC=ON.")
        endif()
        set(_dod3_sdl3 SDL3::SDL3-static)
    else()
        set(_dod3_sdl3 SDL3::SDL3)
    endif()
    message(STATUS "SDL3: ${SDL3_VERSION} (${_dod3_sdl3}, ${SDL3_DIR})")
    find_package(Threads REQUIRED)
    target_link_libraries(${PROJECT_NAME} PRIVATE ${_dod3_sdl3} Threads::Threads ${CMAKE_DL_LIBS})
    if(ANDROID)
        # log/android: __android_log_print; dod3_adrenotools (above): the
        # custom GPU driver's loader, linked but with no compile flags.
        target_link_libraries(${PROJECT_NAME} PRIVATE log android dod3_adrenotools)
        target_compile_options(${PROJECT_NAME} PRIVATE
            -march=armv8-a
            -fvisibility=hidden
            $<$<COMPILE_LANGUAGE:CXX>:-fvisibility-inlines-hidden>)
        target_link_options(${PROJECT_NAME} PRIVATE -Wl,-z,max-page-size=16384 -Wl,-Bsymbolic)
    endif()
    # No rpath: everything dod3 links is the system's (tools/package_linux.sh
    # checks), and an rpath CMake writes empty entries into searches the
    # current directory.
    set_target_properties(${PROJECT_NAME} PROPERTIES SKIP_BUILD_RPATH ON)
endif()
# Windows: SDL3.dll beside dod3.exe (the runtime reads the controllers
# through it). vcpkg's toolchain file copies the libraries a program needs by
# itself; this covers an SDL3 found any other way (SDL's own package).
if(WIN32)
    find_package(SDL3 CONFIG QUIET)
    if(TARGET SDL3::SDL3-shared)
        add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "$<TARGET_FILE:SDL3::SDL3-shared>" "$<TARGET_FILE_DIR:${PROJECT_NAME}>"
            VERBATIM)
        message(STATUS "SDL3: ${SDL3_VERSION} (${SDL3_DIR})")
    endif()
endif()

# The community's controller mappings (third_party/gamecontrollerdb), beside
# the executable, where the runtime's pad code looks for them: pads SDL has
# no mapping of its own for -- a third-party one in its DirectInput mode --
# are controllers with it. (A macOS bundle carries its copy in Resources; a
# console reads its own pad.)
if(NOT APPLE AND NOT DOD3_HOST_CONSOLE)
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/third_party/gamecontrollerdb/gamecontrollerdb.txt"
                "$<TARGET_FILE_DIR:${PROJECT_NAME}>/gamecontrollerdb.txt"
        VERBATIM)
endif()

# The photo mode's placeholder logo (src/res/photomode_logo.png), beside the
# executable where dod3.ini is: the player replaces it with their own. (A
# macOS bundle carries its copy in Resources, an Android app in its assets, a
# console's folder as photomode_logo.default.png: the packages put them there.)
if(NOT APPLE AND NOT DOD3_HOST_CONSOLE)
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/src/res/photomode_logo.png"
                "$<TARGET_FILE_DIR:${PROJECT_NAME}>/photomode_logo.png"
        VERBATIM)
endif()

# The runtime is C++, and on Apple also Objective-C. Letting CMake infer the
# link language from the generated C would leave the C++ standard library out.
set_target_properties(${PROJECT_NAME} PROPERTIES LINKER_LANGUAGE CXX)

# Windows system import libraries. dbghelp symbolizes crash-handler addresses
# against the PDB, user32 and gdi32 are what the backend's window and its GDI
# present are made of, and winmm is timeBeginPeriod. None of the four names
# anything a POSIX linker can find; the D3D12 backend's own imports come in
# through the #pragma comment(lib) in libs/video/rsx_d3d12_backend.c.
if(WIN32)
    target_link_libraries(${PROJECT_NAME} PRIVATE
        dbghelp
        user32
        gdi32
        winmm
    )
    # dxgi.dll and d3d12.dll load on the first call, not at process start. A
    # Vulkan run then maps Windows' dxgi.dll by its path (src/os/win32/dxgi_pin.h)
    # before the AMD driver asks for "dxgi.dll". Without the delay, the loader
    # maps a dxgi.dll beside dod3.exe first — ReShade's DirectX install — and
    # that proxy crashes the driver (issue #44). Direct3D 12 still finds the
    # file beside the game, which is how ReShade hooks it.
    target_link_options(${PROJECT_NAME} PRIVATE
        "/DELAYLOAD:dxgi.dll"
        "/DELAYLOAD:d3d12.dll")
    target_link_libraries(${PROJECT_NAME} PRIVATE delayimp)
    # A windowed program, so a double-click opens no console. Output still goes
    # wherever a parent redirects it (the scripts' logs), else to the parent
    # terminal's console, else to dod3.log beside the executable (main.cpp,
    # win_stdio_init). -DDOD3_CONSOLE=ON builds a console program again.
    option(DOD3_CONSOLE "Link dod3.exe as a console program" OFF)
    if(NOT DOD3_CONSOLE)
        target_link_options(${PROJECT_NAME} PRIVATE /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup)
    endif()
endif()

# ---------------------------------------------------------------------------
# Compiler-specific flags
# ---------------------------------------------------------------------------
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(${PROJECT_NAME} PRIVATE
        -Wall -Wextra -Wno-unused-parameter
        -fno-strict-aliasing
    )
elseif(MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE
        /W3 /wd4100 /wd4244 /wd4267
        /Zc:__cplusplus         # report correct __cplusplus value
        # ppu_recomp.h defines PPU_FENCE, the lowering of the guest's
        # sync/lwsync/eieio/isync, and in C that is <stdatomic.h>. The lifter
        # writes C++ by default, but --single-file writes ppu_recomp.c, and a
        # port that took it would not compile without this. The runtime's own
        # build already carries the same flag for the same reason.
        /experimental:c11atomics
    )
    target_compile_definitions(${PROJECT_NAME} PRIVATE
        _CRT_SECURE_NO_WARNINGS
    )
endif()

# The lifted translation units are machine-generated and can run to hundreds of
# thousands of lines each, so they get their own flags:
#
#   - warnings off. They are about generated code and nobody will act on them,
#     and at this volume they bury the diagnostics that matter.
#   - no floating-point contraction. arm64 fuses a multiply and an add by
#     default; a PPC fmadd is spelt as one where the lifter means one.
#   - /bigobj on MSVC. A single lifted file routinely passes the 65,536-section
#     limit of the default object format.
#   - on x86-64 with clang-cl, DOD3_X86_LEVEL (default x86-64-v3: AVX2, FMA,
#     BMI, LZCNT, MOVBE -- any Intel since Haswell, any AMD since Excavator).
#     At the baseline level every lifted fmadd is a call into the C runtime's
#     fma(), sqrt() and trunc() are calls as well, cntlzw is a bsr with a
#     branch around it, and the AltiVec byte shuffles have no pshufb. With the
#     level raised contraction has to be switched off by name, as it is on
#     arm64, and -fno-math-errno lets sqrt be the instruction. main.cpp checks
#     the CPU at start (DOD3_X86_V3). Set DOD3_X86_LEVEL to x86-64-v2 for a
#     build for processors without AVX2 and FMA (SSE4.2 and POPCNT: Intel
#     since Nehalem, AMD since Bulldozer); main.cpp checks for that level
#     instead (DOD3_X86_V2). The SPU code follows the same choice (above).
#     An empty string is no level at all, but the lifted AltiVec helpers
#     still need SSSE3 and SSE4.1.
#   - no on-demand guards on thread-local reads (clang-cl). The lifted code
#     reads one thread-local, the tail-call trampoline, after every call that
#     may leave it set; as a C++ extern thread-local each read first tests
#     whether the module's dynamic TLS initialisers have run on this thread,
#     which an executable's always have. The check and its call were 20 of
#     the 43 instructions of a call-and-drain.
if(MSVC)
    set(_recomp_opts "/w;/bigobj")
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        list(APPEND _recomp_opts "/Zc:tlsGuards-")
    endif()
    # DOD3_RECOMP_OPT: extra options for the lifted TUs alone (a compile
    # experiment: -DDOD3_RECOMP_OPT=/clang:-O3 in a build folder of its own).
    set(DOD3_RECOMP_OPT "" CACHE STRING "Extra compile options for the lifted PPU code")
    if(DOD3_RECOMP_OPT)
        list(APPEND _recomp_opts ${DOD3_RECOMP_OPT})
    endif()
    # DOD3_PGO: profile-guided optimisation of the lifted PPU code alone.
    #   generate       instrument the lifted TUs (IR profile counters; the
    #                  profile runtime comes from LLVM's resource directory)
    #                  and let main.cpp write the profile every 30 s and on
    #                  exit (LLVM_PROFILE_FILE names it);
    #   use:<profdata> compile them on a merged profile
    #                  (llvm-profdata merge -o lifted.profdata *.profraw).
    # Each in a build folder of its own: the profile is tied to the lift.
    set(DOD3_PGO "" CACHE STRING "Profile-guided optimisation of the lifted code: generate, or use:<profdata>")
    if(DOD3_PGO STREQUAL "generate")
        list(APPEND _recomp_opts "/clang:-fprofile-generate")
        get_filename_component(_llvm_bin "${CMAKE_CXX_COMPILER}" DIRECTORY)
        file(GLOB _profile_rt "${_llvm_bin}/../lib/clang/*/lib/windows/clang_rt.profile-x86_64.lib")
        if(NOT _profile_rt)
            message(FATAL_ERROR "DOD3_PGO=generate: clang_rt.profile-x86_64.lib not found under ${_llvm_bin}/../lib/clang")
        endif()
        list(GET _profile_rt -1 _profile_rt)
        target_link_libraries(${PROJECT_NAME} PRIVATE "${_profile_rt}")
        set_property(SOURCE src/main.cpp APPEND PROPERTY COMPILE_DEFINITIONS DOD3_PGO_GENERATE)
        message(STATUS "PGO:             instrumented lifted code (${_profile_rt})")
    elseif(DOD3_PGO MATCHES "^use:(.+)$")
        get_filename_component(_profdata "${CMAKE_MATCH_1}" ABSOLUTE)
        if(NOT EXISTS "${_profdata}")
            message(FATAL_ERROR "DOD3_PGO=use: no profile at ${_profdata}")
        endif()
        list(APPEND _recomp_opts "/clang:-fprofile-use=${_profdata}"
             "/clang:-Wno-profile-instr-unprofiled" "/clang:-Wno-profile-instr-out-of-date")
        message(STATUS "PGO:             lifted code optimised on ${_profdata}")
    elseif(DOD3_PGO)
        message(FATAL_ERROR "DOD3_PGO must be empty, generate, or use:<profdata>")
    endif()
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang" AND CMAKE_SYSTEM_PROCESSOR MATCHES "AMD64|x86_64")
        set(DOD3_X86_LEVEL "x86-64-v3" CACHE STRING
            "-march for the lifted PPU code on x86-64 (empty: baseline x86-64)")
        if(DOD3_X86_LEVEL)
            list(APPEND _recomp_opts "-march=${DOD3_X86_LEVEL}"
                 "/clang:-ffp-contract=off" "/clang:-fno-math-errno")
            if(DOD3_X86_LEVEL MATCHES "v3|v4|haswell|skylake|znver")
                set_property(SOURCE src/main.cpp APPEND PROPERTY COMPILE_DEFINITIONS DOD3_X86_V3)
            elseif(DOD3_X86_LEVEL MATCHES "v2")
                set_property(SOURCE src/main.cpp APPEND PROPERTY COMPILE_DEFINITIONS DOD3_X86_V2)
            endif()
        endif()
    endif()
    set_source_files_properties(${RECOMP_SOURCES} PROPERTIES
        COMPILE_OPTIONS "${_recomp_opts}")
else()
    set(_recomp_opts "-w;-ffp-contract=off")
    # Android: the NDK's toolchain file builds everything with -g and
    # -fstack-protector-strong. For the lifted code the debug info alone was
    # more than this machine's memory (ten compiles swapping for half an
    # hour), and a stack check in every lifted function is a cost with
    # nothing to find. The port's own code keeps both.
    if(ANDROID)
        list(APPEND _recomp_opts "-g0" "-fno-stack-protector")
    endif()
    # Linux on x86-64: the Windows build's level (DOD3_X86_LEVEL, above), for
    # the same reasons -- fused fmadd, sqrt and trunc as instructions, lzcnt,
    # pshufb. The Steam Deck's Zen 2 has all of x86-64-v3.
    # A console with an x86-64 processor: the same switches, so the lifted
    # code rounds as it does on Windows and Linux (no contraction; a lifted
    # fmadd one fused instruction; sqrt the instruction). The Linux stand-in
    # takes the level too. The PlayStation 5's compiler targets the console's
    # own processor without being asked (Zen 2: all of x86-64-v3, and tuned
    # for it), so the level is left empty there and means that processor.
    # The PlayStation 4's likewise: its toolchain passes -march=btver2
    # (Jaguar: no AVX2, no FMA, no BMI2), so x86-64-v3 would not run there,
    # and a lifted fmadd is the C library's fma(), exact and slow.
    if((DOD3_LINUX OR DOD3_HOST_CONSOLE) AND CMAKE_SYSTEM_PROCESSOR MATCHES "AMD64|x86_64")
        set(_dod3_x86_level "x86-64-v3")
        if(PS3RECOMP_CONSOLE MATCHES "^(ps5|ps4)$")
            set(_dod3_x86_level "")
        endif()
        set(DOD3_X86_LEVEL "${_dod3_x86_level}" CACHE STRING
            "-march for the lifted PPU code on x86-64 (empty: baseline x86-64; on a console, its compiler's own)")
        if(DOD3_X86_LEVEL)
            list(APPEND _recomp_opts "-march=${DOD3_X86_LEVEL}" "-fno-math-errno")
            if(DOD3_X86_LEVEL MATCHES "v3|v4|haswell|skylake|znver")
                set_property(SOURCE src/main.cpp APPEND PROPERTY COMPILE_DEFINITIONS DOD3_X86_V3)
            elseif(DOD3_X86_LEVEL MATCHES "v2" AND NOT DOD3_HOST_CONSOLE)
                set_property(SOURCE src/main.cpp APPEND PROPERTY COMPILE_DEFINITIONS DOD3_X86_V2)
            endif()
        elseif(DOD3_HOST_CONSOLE)
            list(APPEND _recomp_opts "-fno-math-errno")
        endif()
    endif()
    # DOD3_PGO on Linux: as with clang-cl above, in clang's own spelling (the
    # driver links the profile runtime). generate, then run the game (it
    # writes LLVM_PROFILE_FILE every 30 s and on exit), then
    # llvm-profdata merge -o lifted.profdata *.profraw, then use:<profdata>.
    if(DOD3_LINUX OR ANDROID)
        set(DOD3_PGO "" CACHE STRING "Profile-guided optimisation of the lifted code: generate, or use:<profdata>")
        if(DOD3_PGO STREQUAL "generate")
            list(APPEND _recomp_opts "-fprofile-generate")
            target_link_options(${PROJECT_NAME} PRIVATE -fprofile-generate)
            set_property(SOURCE src/main.cpp APPEND PROPERTY COMPILE_DEFINITIONS DOD3_PGO_GENERATE)
            message(STATUS "PGO:             instrumented lifted code")
        elseif(DOD3_PGO MATCHES "^use:(.+)$")
            get_filename_component(_profdata "${CMAKE_MATCH_1}" ABSOLUTE)
            if(NOT EXISTS "${_profdata}")
                message(FATAL_ERROR "DOD3_PGO=use: no profile at ${_profdata}")
            endif()
            list(APPEND _recomp_opts "-fprofile-use=${_profdata}"
                 "-Wno-profile-instr-unprofiled" "-Wno-profile-instr-out-of-date")
            message(STATUS "PGO:             lifted code optimised on ${_profdata}")
        elseif(DOD3_PGO)
            message(FATAL_ERROR "DOD3_PGO must be empty, generate, or use:<profdata>")
        endif()
    endif()
    # DOD3_PPU_FMA_FAST: lifted code without an FMA instruction gets the C
    # library's fma() through ps3recomp's runtime/ppu/ppu_fma_fast.h, which
    # computes the single-precision case (both factors floats, the product
    # exact in double) as one rounded add, bit for bit the same, and calls
    # fma() for the rest. On for the PlayStation 4 (Jaguar: no FMA, musl's
    # software fma 12 ns a call); a console's rules on Linux built without FMA
    # (-DDOD3_X86_LEVEL=x86-64-v2) may take it to be tried. A build with the
    # instruction gains nothing from it.
    if(PS3RECOMP_CONSOLE STREQUAL "ps4")
        set(_dod3_fma_fast_default ON)
    else()
        set(_dod3_fma_fast_default OFF)
    endif()
    option(DOD3_PPU_FMA_FAST "Lifted code: an exact single-precision fast path in front of fma() (a build without FMA)"
           ${_dod3_fma_fast_default})
    if(DOD3_PPU_FMA_FAST)
        list(APPEND _recomp_opts "-include" "${PS3RECOMP_DIR}/runtime/ppu/ppu_fma_fast.h")
        message(STATUS "Lifted fma():    runtime/ppu/ppu_fma_fast.h in front of it")
    endif()
    set_source_files_properties(${RECOMP_SOURCES} PROPERTIES
        COMPILE_OPTIONS "${_recomp_opts}")
endif()
# The native collision test (src/patches/collision_native.cpp, generated from
# the lifted body) must round exactly as the lifted code does: the same
# x86 level (a fused fma instruction, which flushes denormals as the thread's
# MXCSR says, where the C runtime's fma() does not), no contraction, no errno.
if(MSVC)
    set(_native_fp_opts "")
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang" AND DOD3_X86_LEVEL)
        set(_native_fp_opts "-march=${DOD3_X86_LEVEL};/clang:-ffp-contract=off;/clang:-fno-math-errno")
    endif()
else()
    set(_native_fp_opts "-ffp-contract=off")
    if((DOD3_LINUX OR DOD3_HOST_CONSOLE) AND DOD3_X86_LEVEL)
        set(_native_fp_opts "-march=${DOD3_X86_LEVEL};-ffp-contract=off;-fno-math-errno")
    elseif(DOD3_HOST_CONSOLE AND CMAKE_SYSTEM_PROCESSOR MATCHES "AMD64|x86_64")
        set(_native_fp_opts "-ffp-contract=off;-fno-math-errno")
    endif()
endif()
if(_native_fp_opts)
    set_property(SOURCE src/patches/collision_native.cpp APPEND PROPERTY COMPILE_OPTIONS "${_native_fp_opts}")
endif()
# DOD3_DECOMP_DIR: a folder of native bodies for hooked lifted functions
# (src/cpu/decomp.h), the src/ of a dod3-decomp checkout after its
# tools/gen.py: its fn/*.cpp, compiled with the lifted code's floating-point
# options, and its gen/*.cpp (the hooks, the table, and the lifted copies the
# check mode compares with). The lift must have those functions hooked
# (gen.py's renamed lift). Empty: none, and nothing of it in the build.
# DOD3_DECOMP=ON (above) sets both from the decomp/ submodule.
if(NOT DOD3_DECOMP)
    set(_dod3_decomp_src "${DOD3_DECOMP_DIR}")
endif()
if(_dod3_decomp_src)
    file(GLOB DOD3_DECOMP_SOURCES CONFIGURE_DEPENDS "${_dod3_decomp_src}/fn/*.cpp")
    file(GLOB DOD3_DECOMP_GEN CONFIGURE_DEPENDS "${_dod3_decomp_src}/gen/*.cpp")
    target_sources(${PROJECT_NAME} PRIVATE src/cpu/decomp.cpp ${DOD3_DECOMP_SOURCES} ${DOD3_DECOMP_GEN})
    set_property(SOURCE src/cpu/decomp.cpp ${DOD3_DECOMP_SOURCES} ${DOD3_DECOMP_GEN} APPEND PROPERTY INCLUDE_DIRECTORIES
                 "${CMAKE_CURRENT_SOURCE_DIR}/src;${_dod3_decomp_src};${PS3RECOMP_DIR}/runtime/ppu")
    set_property(SOURCE ${DOD3_DECOMP_SOURCES} ${DOD3_DECOMP_GEN} APPEND PROPERTY COMPILE_OPTIONS "${_native_fp_opts}")
    set_property(SOURCE ${DOD3_DECOMP_GEN} APPEND PROPERTY COMPILE_OPTIONS "-w")
    if(ANDROID)   # its files are copies of lifted code: no debug info, as the lift (above)
        set_property(SOURCE ${DOD3_DECOMP_GEN} APPEND PROPERTY COMPILE_OPTIONS "-g0;-fno-stack-protector")
    endif()
    # The bodies' fused multiply-adds (__builtin_fma, mostly on floats) through
    # the same exact fast path as the lifted code's (DOD3_PPU_FMA_FAST, above).
    if(DOD3_PPU_FMA_FAST)
        set_property(SOURCE ${DOD3_DECOMP_SOURCES} APPEND PROPERTY COMPILE_OPTIONS
                     "-include;${PS3RECOMP_DIR}/runtime/ppu/ppu_fma_fast.h")
        set_property(SOURCE ${DOD3_DECOMP_SOURCES} APPEND PROPERTY COMPILE_DEFINITIONS PPU_FMA_FAST_BUILTIN)
    endif()
    set_property(SOURCE src/main.cpp APPEND PROPERTY COMPILE_DEFINITIONS DOD3_DECOMP)
    set_property(SOURCE ${DOD3_DECOMP_SOURCES} ${DOD3_DECOMP_GEN} APPEND PROPERTY COMPILE_DEFINITIONS DOD3_SCRIPT_POST_DEC)
    list(LENGTH DOD3_DECOMP_SOURCES _n_decomp)
    message(STATUS "Native bodies:   ${_n_decomp} file(s) in ${_dod3_decomp_src}")
endif()
# PPU_INLINE_VM: the lifted code's loads and stores inline the runtime's fast
# path (ps3recomp/runtime/ppu/ppu_vm_fast.h) instead of calling vm_read*/
# vm_write*. The render thread spent ~60% of its time in those calls. The
# lifted libsre too: it includes the game's ppu_recomp.h, and since the v0.18
# lifter, code lifted without PPU_INLINE_VM needs that header's per-function
# memory model, which a header from an older lift does not have.
option(DOD3_INLINE_VM "Inline the guest-memory fast path into the lifted code" ON)
if(DOD3_INLINE_VM)
    set_property(SOURCE ${RECOMP_SOURCES} ${LIBSRE_LIFTED_CPP} APPEND PROPERTY COMPILE_DEFINITIONS PPU_INLINE_VM)
endif()
set_property(SOURCE ${RECOMP_SOURCES} APPEND PROPERTY INCLUDE_DIRECTORIES "${PS3RECOMP_DIR}/runtime/ppu")

# ---------------------------------------------------------------------------
# Nintendo Switch
# ---------------------------------------------------------------------------
# The program packed as a title's program files, dod3.nsp (the runtime's
# ps3_switch_program: ps3recomp/docs/SWITCH.md). The title's folder on the
# console is sdmc:/switch/dod3/. DOD3_SWITCH_HEAP_MB is the heap: the C
# library's memory, every thread's stack and the Vulkan driver's memory; the
# rest of the process's memory is what the guest's is committed from.
if(PS3RECOMP_CONSOLE STREQUAL "switch" AND DOD3_LINKS_PROGRAM)
    set(DOD3_SWITCH_HEAP_MB 1536 CACHE STRING "The Switch title's heap, in MiB")
    ps3_switch_program(${PROJECT_NAME} NAME dod3 TITLE_ID 0x0100D0D300000000
        HEAP_MB ${DOD3_SWITCH_HEAP_MB} MAIN_STACK 0x800000)
endif()
# The lifted code without debug information there: devkitPro's Release flags
# carry -g, and with it one lifted unit (33 to 48 MB of source) takes the
# compiler over 10 GB and its assembler over 13 GB, against about 5 to 7 GB
# without. The native bodies' generated files are copies of lifted code too.
if(PS3RECOMP_CONSOLE STREQUAL "switch")
    set_property(SOURCE ${RECOMP_SOURCES} APPEND PROPERTY COMPILE_OPTIONS "-g0")
    if(DOD3_DECOMP_GEN)
        set_property(SOURCE ${DOD3_DECOMP_GEN} APPEND PROPERTY COMPILE_OPTIONS "-g0")
    endif()
endif()
# DOD3_SWITCH_EMULATOR: a build to run in an emulator of the console, which
# is not the console. The lifted SPU code's helpers in plain C instead of
# NEON: the float ones narrow with FCVTXN (round to odd), which the console's
# processor has and the emulator this was tried in (Ryujinx 1.3.351) ends on.
# Slower SPU code, so not for the console itself.
option(DOD3_SWITCH_EMULATOR "Switch: a build for an emulator (the SPU helpers in plain C)" OFF)
if(PS3RECOMP_CONSOLE STREQUAL "switch" AND DOD3_SWITCH_EMULATOR)
    set_property(SOURCE ${SPU_SOURCES} APPEND PROPERTY COMPILE_DEFINITIONS SPU_SCALAR_HELPERS)
    target_compile_definitions(ps3recomp_runtime PRIVATE SPU_SCALAR_HELPERS)
endif()

# ---------------------------------------------------------------------------
# Install
# ---------------------------------------------------------------------------
if(DOD3_LINKS_PROGRAM)
    install(TARGETS ${PROJECT_NAME} RUNTIME DESTINATION bin)
endif()
