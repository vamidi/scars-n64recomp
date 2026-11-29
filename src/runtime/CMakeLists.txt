add_executable(scars
    main.cpp
    audio_hle.cpp
    audio_out.cpp
    crash_handler.cpp
    guest_hw.cpp
    guest_pak.cpp
    guest_pfs.cpp
    guest_mmio.cpp
    scars_game.cpp
    scars_log.cpp
    scars_overlays.cpp
    trace_backend.cpp
    ultra_stubs_scars.cpp)

if(SCARS_SWITCH)
    # Horizon-specific platform pieces. switch_compat.c fills the devkitA64
    # newlib gaps (mmap/mprotect, timegm, entropy, ...); the include directory
    # must precede the sysroot so newlib's missing <dlfcn.h>/<sys/mman.h> are
    # satisfied.
    target_sources(scars PRIVATE
        switch/switch_platform.cpp
        switch/switch_rt64_window.cpp
        switch/switch_compat.c
        switch/switch_egl_stubs.c)
    target_include_directories(scars BEFORE PRIVATE switch/include)
    target_compile_definitions(scars PRIVATE
        SCARS_SWITCH=1
        SCARS_SWITCH_NFD_STUB=1)
endif()

target_compile_definitions(scars PRIVATE
    SCARS_VERSION="${SCARS_VERSION}"
    # RT64's hlsl++ breaks if Windows.h's min/max macros are visible.
    NOMINMAX)

target_link_libraries(scars PRIVATE librecomp ultramodern)

# Optional exact-aspMain backend. rsp_cpu.c is GPL-3.0; enabling this makes the
# resulting distribution GPL-3.0. It needs clang's vector extensions, so the
# object is built with clang-cl even though the game uses MSVC.
option(SCARS_KYUJO_RSP "Build the optional GPL Kyujo RSP interpreter backend" OFF)
if(SCARS_KYUJO_RSP)
    target_sources(scars PRIVATE rsp_interp.cpp)
    target_compile_definitions(scars PRIVATE SCARS_HAVE_KYUJO_RSP=1)

    find_program(KYUJO_CLANG_CL NAMES clang-cl
        HINTS
            "C:/Program Files/Microsoft Visual Studio/18/Community/VC/Tools/Llvm/x64/bin"
            "C:/Program Files/Microsoft Visual Studio/17/Community/VC/Tools/Llvm/x64/bin")
    if(NOT KYUJO_CLANG_CL)
        message(FATAL_ERROR "SCARS_KYUJO_RSP requires clang-cl (Visual Studio LLVM)")
    endif()

    set(KYUJO_RSP_OBJ "${CMAKE_CURRENT_BINARY_DIR}/kyujo_rsp.obj")
    add_custom_command(
        OUTPUT "${KYUJO_RSP_OBJ}"
        COMMAND "${KYUJO_CLANG_CL}" /nologo /O2 /MD /c /TC
            /I${CMAKE_SOURCE_DIR}/thirdparty/kyujo_rsp
            /Fo${KYUJO_RSP_OBJ}
            ${CMAKE_SOURCE_DIR}/thirdparty/kyujo_rsp/rsp_cpu.c
        DEPENDS
            "${CMAKE_SOURCE_DIR}/thirdparty/kyujo_rsp/rsp_cpu.c"
            "${CMAKE_SOURCE_DIR}/thirdparty/kyujo_rsp/sp_shared.h"
            "${CMAKE_SOURCE_DIR}/thirdparty/kyujo_rsp/platform.h"
        COMMENT "Compiling Kyujo RSP interpreter (GPL-3.0, optional backend)"
        VERBATIM)
    set_source_files_properties("${KYUJO_RSP_OBJ}" PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)
    target_sources(scars PRIVATE "${KYUJO_RSP_OBJ}")
    add_custom_target(kyujo_rsp_build DEPENDS "${KYUJO_RSP_OBJ}")
    add_dependencies(scars kyujo_rsp_build)
endif()

if(WIN32)
    # ultramodern's timer code uses the multimedia timer API.
    target_link_libraries(scars PRIVATE winmm)
    # crash_handler.cpp symbolizes stacks with DbgHelp.
    target_link_libraries(scars PRIVATE dbghelp)
endif()

if(SCARS_RENDERER_SDL_RT64)
    target_sources(scars PRIVATE
        sdl_frontend.cpp
        rt64_renderer.cpp)
    # RT64 sets these at directory scope for its own sources, so a consumer that
    # includes its headers must set them too: HLSL_CPU selects hlsl++'s CPU
    # implementation, which the API headers depend on.
    target_compile_definitions(scars PRIVATE
        SCARS_RENDERER_SDL_RT64=1
        SDL_MAIN_HANDLED
        HLSL_CPU
        FFX_GCC
        IMGUI_IMPL_VULKAN_NO_PROTOTYPES)
    # RT64 uses directory-scoped include_directories() for its own contrib tree,
    # so consumers have to repeat them; the plume/plume-contrib paths arrive via
    # the rt64 link, these are the rest (hlsl++ is what rt64_hlslpp.h needs).
    target_include_directories(scars PRIVATE
        "${SCARS_RT64_DIR}/src"
        "${SCARS_RT64_DIR}/src/contrib"
        "${SCARS_RT64_DIR}/src/contrib/plume"
        "${SCARS_RT64_DIR}/src/contrib/imgui"
        "${SCARS_RT64_DIR}/src/contrib/hlslpp/include"
        "${SCARS_RT64_DIR}/src/contrib/mupen64plus-core/src/api"
        "${SCARS_RT64_DIR}/src/contrib/nativefiledialog-extended/src/include"
        "${SCARS_RT64_SDL2_DIR}/include")
    target_link_libraries(scars PRIVATE rt64)
    if(WIN32)
        target_link_directories(scars PRIVATE "${SCARS_RT64_SDL2_DIR}/lib/x64")
        # SDL2main is deliberately not linked: this is a console executable
        # with its own main(), and SDL_MAIN_HANDLED disables the rename.
        target_link_libraries(scars PRIVATE SDL2)
        add_custom_command(TARGET scars POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${SCARS_RT64_SDL2_DIR}/lib/x64/SDL2.dll" "$<TARGET_FILE_DIR:scars>"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                ${SCARS_RT64_DXC_DLLS} "$<TARGET_FILE_DIR:scars>"
            COMMENT "Staging SDL2.dll and the DXC shader compiler next to scars.exe")
    else()
        target_link_libraries(scars PRIVATE SDL2::SDL2)
        if(SCARS_SWITCH AND TARGET nxvk::nxvk)
            # nxvk supplies the console's libvulkan for RT64's backend.
            target_link_libraries(scars PRIVATE nxvk::nxvk)
        endif()
    endif()
endif()

# Recompiled RSP microcode (build/generated_rsp via the generate-rsp target).
# Without it the runtime falls back to the tracing RSP stub.
set(SCARS_GENERATED_RSP "${CMAKE_SOURCE_DIR}/build/generated_rsp/aspMain.cpp")
if(EXISTS "${SCARS_GENERATED_RSP}")
    target_sources(scars PRIVATE "${SCARS_GENERATED_RSP}")
    target_compile_definitions(scars PRIVATE SCARS_HAVE_RECOMP_ASPMAIN=1)
    message(STATUS "scars: compiling the recompiled audio microcode")
else()
    message(STATUS "scars: no recompiled RSP microcode (run the generate-rsp target)")
endif()

if(SCARS_LINK_GENERATED)
    include("${CMAKE_SOURCE_DIR}/cmake/ScarsGeneratedPayload.cmake")
    scars_link_generated_payload(scars)
    # scars_overlays.cpp includes the generated recomp_overlays.inl.
    target_include_directories(scars PRIVATE "${SCARS_GENERATED_DIR}")
endif()

# Nintendo Switch package: build the .nro next to the executable. This has to
# live in the directory that creates the `scars` target.
if(SCARS_SWITCH)
    set(SCARS_NACP_TEXT "${CMAKE_BINARY_DIR}/scars.nacp.txt")
    set(SCARS_NACP_FILE "${CMAKE_BINARY_DIR}/scars.nacp")
    set(SCARS_NRO_FILE "${CMAKE_BINARY_DIR}/scars.nro")
    configure_file("${CMAKE_SOURCE_DIR}/cmake/switch/app.nacp.template"
                   "${SCARS_NACP_TEXT}" @ONLY)
    add_custom_command(TARGET scars POST_BUILD
        COMMAND "${NX_NACPTOOL_EXE}" --create
                "${SCARS_SWITCH_NRO_TITLE}" "${SCARS_SWITCH_NRO_AUTHOR}" "${SCARS_VERSION}"
                "${SCARS_NACP_FILE}" --titleid=${SCARS_SWITCH_NRO_TITLEID}
        COMMAND "${NX_ELF2NRO_EXE}" "$<TARGET_FILE:scars>" "${SCARS_NRO_FILE}"
                --nacp=${SCARS_NACP_FILE} --icon=${NX_DEFAULT_ICON}
        COMMENT "Packaging scars.nro (nacptool + elf2nro)"
        VERBATIM)
endif()

