# xmow - X-Men Origins: Wolverine (Xbox 360, retail disc, no title update) on the Nintendo Switch.
# App layer from gears2-nx (VasilkovND, GPL-3) adapted to Wolverine by XMOW-nx. See docs/referencias.md.
#
# The recompiled game code is generated from your own default.xex by tools/codegen.ps1. Point GOW2_CODEGEN_DIR at
# its output. At configure time tools/prepare_tree.py mirrors generated/default/ (hard links or copies, not symlinks)
# with a Switch PCH (tools/make_nx_pch.py). tools/build.ps1 does all of it.

cmake_minimum_required(VERSION 3.25)
project(xmow LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 0.1.26 (pesquisa-fps-picos.md item 8, from the renut ultimate base app/CMakeLists.txt): -mearly-ra=none for everything
# compiled for the console, SDK included (set here, before gow2_switch.cmake adds the SDK, so its targets get it too) and
# on the link. devkitA64 GCC 16.1 runs an AArch64 "early register allocation" pass at -O2 and above (-mearly-ra=all); in
# Peggle 2's console build it dropped table lookups of the NEON vperm helper (rex/ppc/intrinsics.h, two-register tbl)
# and large textures came out as garbage on the console only. A correctness guard, not a speed flag.
# XMOW_EARLY_RA=ON puts the compiler's default back.
option(XMOW_EARLY_RA "Leave GCC's AArch64 early register allocation pass on (miscompiles, see above)" OFF)
if(NOT XMOW_EARLY_RA)
    add_compile_options($<$<COMPILE_LANGUAGE:C,CXX>:-mearly-ra=none>)
    add_link_options(-mearly-ra=none)
    message(STATUS "xmow: -mearly-ra=none")
endif()
# 0.1.26: -fno-math-errno on the recompiled units (cmake/gow2_switch.cmake) and the app's own files (below). Exact: sqrt
# and friends become one instruction instead of a check plus a possible libm call that only sets errno, which the
# recompiled code never reads (no -ffinite-math-only, no -fno-trapping-math: NaN/Inf and flush-mode semantics unchanged).
option(XMOW_MATH_ERRNO_OFF "-fno-math-errno on the recompiled code and the app" ON)

include(cmake/gow2_switch.cmake)

if(NOT REXGLUE_SWITCH_DEKO3D)
    message(FATAL_ERROR "xmow: only the deko3d build exists (-DREXGLUE_SWITCH_DEKO3D=ON)")
endif()

# Left out of the build on purpose (hard-coded Gears of War 2 guest addresses; the reasons and the TODO lists are in
# the gears2-nx tree): gow2/src/gow2_perf_hooks.cpp (and with it the [esperas] report and the native LZX / mixer / memcpy
# hooks) and gow2/src/gow2_memory_hooks.cpp (kept out of src/ so that patch_inline_calls does not read their hooks). src/gow2_game_patches.cpp was removed (it only existed for the Gears patches
# the codegen would have inserted, which tools/codegen.ps1 does not run).
add_executable(xmow
    src/main.cpp
    src/gow2_gpu.cpp
    src/gow2_shaders.cpp
    src/gow2_guards.cpp
    src/gow2_cpu.cpp
    src/gow2_menu.cpp
    src/gow2_painel.cpp
    # XmowGamePatch(id): the switches of the game patches tools/codegen/patch_xmow_jogo.py puts in the code.
    src/xmow_game_patches.cpp
    # Official GPU boost (xmow_gpu_boost cvars; a pthread applies the apm profile).
    src/xmow_gpu_boost.cpp
    # 0.1.35: CPU clock (xmow_cpu_mhz, clkrst per call, worker pthread) and the GPU clock read for the automatic handheld resolution.
    src/xmow_cpu_clock.cpp
    # Direct3D's GPU spin and occlusion GetData hooks (xmow_spin_cede, xmow_consulta_inmediata).
    src/xmow_perf_hooks.cpp
    # 0.1.33: render thread CPU cuts (native RHI shader constant setters, material parameter replay) and their report.
    src/xmow_cpu33.cpp
    src/xmow_cpu33_params.cpp
    src/xmow_cpu33_material.cpp
    # 0.1.34g: CPU EXPERIMENTS on the game thread (particles / HUD at half rate, native memcpy / memset).
    src/xmow_cpu34g.cpp
    # Internal resolution (UE3 ScreenPercentage) and shadow cut on FSystemSettings after LoadFromIni
    # (xmow_escala_interna, xmow_sombras).
    src/xmow_resolucao_interna.cpp
    src/xmow_bench.cpp
    # zh (01/12): Chinese text and font rebuilt from chinese.dat (sdk patch 1047 serves them).
    src/xmow_zh.cpp
    # The shader library reader, shared with the PC tools (shaders/).
    ${CMAKE_CURRENT_SOURCE_DIR}/shaders/ds_shader_library.cpp
)

gow2_setup_target(xmow)
# A variant with the mtmsrd regions as the codegen's process-wide mutex by default (src/gow2_cpu.cpp), to compare.
option(GOW2_MSR_GLOBAL "The mtmsrd regions as one global mutex by default" OFF)
if(GOW2_MSR_GLOBAL)
    set_source_files_properties(src/gow2_cpu.cpp PROPERTIES COMPILE_DEFINITIONS GOW2_MSR_GLOBAL_DEFAULT=1)
    message(STATUS "xmow: mtmsrd regions as one global mutex by default")
endif()
rexglue_switch_add_deko3d(xmow)
target_compile_definitions(xmow PRIVATE GOW2_DEKO3D=1)
if(XMOW_MATH_ERRNO_OFF)
    target_compile_options(xmow PRIVATE -fno-math-errno)
endif()
target_include_directories(xmow PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/shaders ${REXSDK_DIR}/thirdparty/xxHash
    ${REXSDK_DIR}/thirdparty/imgui)  # imstb_truetype.h: the menu text (gow2_painel.cpp)

# The shader create hooks need the two names codegen/names.toml gives the XDK Create*Shader.
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/codegen/names.toml" GOW2_NAMES)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/codegen/names.toml")
if(GOW2_NAMES MATCHES "\nname = \"xmow_D3DDevice_CreateVertexShader\"" AND
   GOW2_NAMES MATCHES "\nname = \"xmow_D3DDevice_CreatePixelShader\"")
    target_sources(xmow PRIVATE src/gow2_shader_dump.cpp)
    message(STATUS "xmow: shader create hooks on")
else()
    message(STATUS "xmow: shader create hooks off (codegen/names.toml has no Create*Shader names)")
endif()

# The version (NACP and the first lines of the log) and what the build was made from.
set(XMOW_NRO_VERSION "1.1.0" CACHE STRING "NACP version")
set(GOW2_VERSION "${XMOW_NRO_VERSION}")
# This folder is not a git repository: the build is identified by the SDK base it was made on.
set(GOW2_COMMIT "sdk-g2.f961303+0001-0050+1001+1002+1003+1004+1005+1006+1007-1039, codegen loteA+loteB+loteC (gerador fork LoS)+lote2 (skip_msr, nv/non-arg locals, elide_lr, fp modeless/lookahead)")
target_compile_definitions(xmow PRIVATE GOW2_VERSION="${GOW2_VERSION}" GOW2_COMMIT="${GOW2_COMMIT}")

# 0.1.37: link-time (LTO) and profile-guided (PGO) optimisation of the Switch build, from lp3-nx (app/CMakeLists.txt
# BANJO_SWITCH_LTO / BANJO_PGO, itself from sa2-nx; GPL-3.0). Both OFF by default: the everyday build folder (bld-g2) is
# unchanged; a release is built in folders of its own (see docs/build.md, PGO + LTO build).
#   - XMOW_SWITCH_LTO: the recompiled game (xmow_recomp) and the app (xmow) are compiled to GIMPLE (-flto
#     -fno-fat-lto-objects) and optimised as one program at the link (-flto=N -flto-partition=balanced). The SDK
#     libraries stay out (lp3's SDK_OPT is a later idea). The link repeats -ffp-contract=off and -fno-strict-aliasing
#     (LTRANS must not fuse what the compile stage kept apart) and xxHash gets XXH_FORCE_MEMORY_ACCESS=0 (a strict
#     aliasing violation once it is inlined). -mearly-ra=none stays on compile and link (global, above).
#   - XMOW_PGO=generate: an instrumented NRO that streams its branch counts to pgo/ next to the NRO (src/xmow_pgo.cpp;
#     registered in a section, libgcov's exit-time files do not fit the Switch). Value profiling is off.
#   - XMOW_PGO=use: the counts merged on the PC (tools/pgo_merge.py) from XMOW_PGO_DIR: one .gcda per object named by
#     its path in the build folder with # for each separator (-fprofile-prefix-path), so the instrumented and the
#     optimised builds may use different build folders. Code the sessions did not run is compiled as without a profile
#     (-fprofile-partial-training); changed functions keep none (-Wno-coverage-mismatch). With a profile the recompiled
#     code's inliner limits are max-inline-insns-auto 64 and inline-unit-growth 12 (sa2-nx's measurements).
if(REXGLUE_PLATFORM_SWITCH)
    target_sources(xmow PRIVATE src/xmow_pgo.cpp)
    option(XMOW_SWITCH_LTO "Link-time optimisation of the game code and the app (Switch)" OFF)
    set(XMOW_SWITCH_LTO_JOBS "4" CACHE STRING "Parallel LTRANS jobs of the Switch LTO link")
    set(XMOW_SWITCH_INLINE_AUTO "64" CACHE STRING "max-inline-insns-auto of the game code with a profile (empty: the compiler's)")
    set(XMOW_SWITCH_INLINE_UNIT_GROWTH "12" CACHE STRING "inline-unit-growth of the game code with a profile (empty: the compiler's)")
    set(XMOW_PGO "" CACHE STRING "Profile-guided optimisation of the Switch build: empty, generate or use")
    set_property(CACHE XMOW_PGO PROPERTY STRINGS "" generate use)
    set(XMOW_PGO_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../pgo" CACHE PATH "Folder of the PGO profile (.gcda files)")
    set(_xmow_opt_targets xmow_recomp xmow)
    if(XMOW_SWITCH_LTO)
        set(_xmow_lto_compile -flto -fno-fat-lto-objects)
        set(_xmow_lto_link -flto=${XMOW_SWITCH_LTO_JOBS} -flto-partition=balanced -ffp-contract=off -fno-strict-aliasing)
        foreach(target ${_xmow_opt_targets})
            target_compile_options(${target} PRIVATE ${_xmow_lto_compile})
            target_compile_definitions(${target} PRIVATE XXH_FORCE_MEMORY_ACCESS=0)
        endforeach()
        target_link_options(xmow PRIVATE ${_xmow_lto_link})
        message(STATUS "xmow: Switch LTO (${XMOW_SWITCH_LTO_JOBS} jobs)")
    endif()
    get_filename_component(_xmow_pgo_dir "${XMOW_PGO_DIR}" ABSOLUTE)
    file(TO_NATIVE_PATH "${_xmow_pgo_dir}" _xmow_pgo_dir)
    file(TO_NATIVE_PATH "${CMAKE_BINARY_DIR}" _xmow_pgo_prefix)
    if(XMOW_PGO STREQUAL "generate")
        set(_xmow_pgo "-fprofile-generate=${_xmow_pgo_dir}" "-fprofile-prefix-path=${_xmow_pgo_prefix}"
                      -fno-profile-values -fprofile-update=single -fprofile-info-section=gcov_info)
        target_compile_definitions(xmow PRIVATE XMOW_PGO_GENERATE=1)
    elseif(XMOW_PGO STREQUAL "use")
        file(GLOB _xmow_pgo_gcda "${_xmow_pgo_dir}/*.gcda")
        if(NOT _xmow_pgo_gcda)
            message(FATAL_ERROR "XMOW_PGO=use: no profile (.gcda files) in ${_xmow_pgo_dir}. Make one: build with "
                    "-DXMOW_PGO=generate (see docs/build.md), play on the console, then run "
                    "tools/pgo_merge.py on the pgo/ folder it wrote.")
        endif()
        # -fprofile-correction: the counts were taken without atomic updates (-fprofile-update=single) while several
        # threads ran the same code; GCC smooths the few lost increments instead of stopping.
        set(_xmow_pgo "-fprofile-use=${_xmow_pgo_dir}" "-fprofile-prefix-path=${_xmow_pgo_prefix}"
                      -fprofile-correction -fno-profile-values -fprofile-partial-training -Wno-missing-profile
                      -Wno-coverage-mismatch)
        set(_xmow_inline_options "")
        if(XMOW_SWITCH_INLINE_AUTO)
            list(APPEND _xmow_inline_options --param=max-inline-insns-auto=${XMOW_SWITCH_INLINE_AUTO})
        endif()
        if(XMOW_SWITCH_INLINE_UNIT_GROWTH)
            list(APPEND _xmow_inline_options --param=inline-unit-growth=${XMOW_SWITCH_INLINE_UNIT_GROWTH})
        endif()
        if(_xmow_inline_options)
            target_compile_options(xmow_recomp PRIVATE ${_xmow_inline_options})
        endif()
    elseif(XMOW_PGO)
        message(FATAL_ERROR "XMOW_PGO must be empty, generate or use (got ${XMOW_PGO})")
    endif()
    if(XMOW_PGO)
        foreach(target ${_xmow_opt_targets})
            target_compile_options(${target} PRIVATE ${_xmow_pgo})
        endforeach()
        # 09/12 (training NRO): XMOW_PGO_SDK also profiles the SDK's own libraries (kernel, threads/sync, xam, crt,
        # memory, PM4 reader, audio). The deko renderer is already in the xmow target. Third-party code stays out.
        # Generate and use must agree: a profile made with it ON is used with it ON.
        option(XMOW_PGO_SDK "Profile the SDK libraries too (rexruntime, rexcore, rexgpu-xenos, rexaudio, ...)" OFF)
        if(XMOW_PGO_SDK)
            foreach(target rexruntime rexcore rexgpu-xenos rexaudio rexfilesystem rexinput rexui)
                if(TARGET ${target})
                    target_compile_options(${target} PRIVATE ${_xmow_pgo})
                endif()
            endforeach()
            message(STATUS "xmow: PGO also on the SDK libraries")
        endif()
        target_link_options(xmow PRIVATE ${_xmow_pgo})
        message(STATUS "xmow: PGO ${XMOW_PGO} (${_xmow_pgo_dir})")
    endif()
endif()

# Nintendo Switch: xmow.nro. On the SD card: sdmc:/switch/XMOW/XMOW.nro, with game_root/ beside it
# (src/gow2_app.h finds it there). Icon: icon.jpg (256x256 baseline JPEG, game cover cropped).
if(REXGLUE_PLATFORM_SWITCH)
    rexglue_switch_add_nro(xmow
        NAME "X-Men Origins: Wolverine"
        AUTHOR "Author: Houndbr - Base by VasilkovND - gears2-nx"
        VERSION "${GOW2_VERSION}"
        ICON "${CMAKE_CURRENT_SOURCE_DIR}/icon.jpg")
endif()
