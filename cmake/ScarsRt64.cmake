# RT64 renderer dependency.
#
# RT64 is used unmodified (MIT licensed). The checkout lives in
# thirdparty/rt64 (gitignored, ~380 MB): fetch it with tools/fetch_rt64.ps1, or
# point SCARS_RT64_DIR at an existing tree. The same options the Diddy Kong
# Racing port uses apply:
#   RT64_STATIC            - link it into the executable, no rt64.dll
#   RT64_SDL_WINDOW_VULKAN - on non-Windows desktop targets RT64 takes an
#                            SDL_Window*; the Switch target instead uses the
#                            console's VI window (NXVK), like the reference port
set(SCARS_RT64_DIR "${CMAKE_SOURCE_DIR}/thirdparty/rt64"
    CACHE PATH "RT64 checkout used by the RT64 renderer backend")

if(NOT EXISTS "${SCARS_RT64_DIR}/CMakeLists.txt")
    message(FATAL_ERROR
        "RT64 was not found at ${SCARS_RT64_DIR}.\n"
        "Fetch it with: powershell -File tools/fetch_rt64.ps1\n"
        "or configure with -DSCARS_RT64_DIR=<path to an RT64 checkout>.")
endif()

set(RT64_STATIC TRUE CACHE BOOL "Build RT64 as a static library" FORCE)
if(NOT WIN32 AND NOT SCARS_SWITCH)
    set(RT64_SDL_WINDOW_VULKAN TRUE CACHE BOOL "RT64 expects an SDL window" FORCE)
elseif(SCARS_SWITCH)
    # The console has no window manager. plume presents directly into the
    # default VI window; a project-side TU replaces rt64_application_window.cpp.
    set(RT64_SDL_WINDOW_VULKAN FALSE CACHE BOOL "Switch presents through the VI window" FORCE)
endif()

if(SCARS_SWITCH)
    # Make the Switch-specific RT64 patches a configure-time requirement rather
    # than a silent source of confusing compile errors.
    if(NOT EXISTS "${SCARS_RT64_DIR}/.scars-switch")
        message(FATAL_ERROR
            "RT64 at ${SCARS_RT64_DIR} has not been prepared for Switch.\n"
            "Run: powershell -ExecutionPolicy Bypass -File tools/prepare_switch_rt64.ps1")
    endif()
    # RT64 vendors zstd; only the static library is needed on the console, and
    # the CLI programs do not compile against devkitA64 newlib.
    set(ZSTD_BUILD_PROGRAMS OFF CACHE BOOL "No zstd CLI on Switch" FORCE)
    set(ZSTD_BUILD_TESTS OFF CACHE BOOL "No zstd tests on Switch" FORCE)
    set(ZSTD_BUILD_CONTRIB OFF CACHE BOOL "No zstd contrib on Switch" FORCE)
endif()

message(STATUS "SCARS: RT64 from ${SCARS_RT64_DIR}")
add_subdirectory("${SCARS_RT64_DIR}" "${CMAKE_BINARY_DIR}/rt64")

if(SCARS_SWITCH)
    # NXVK is the only Vulkan implementation in the image. plume must create
    # the swapchain for the VI surface, so it sees the VI platform and links
    # the static ICD.
    target_compile_definitions(plume PUBLIC VK_USE_PLATFORM_VI_NN)
    target_link_libraries(plume PUBLIC nxvk::nxvk)

    # devkitA64 newlib has no <dlfcn.h>; volk includes it unconditionally.
    set(_scars_switch_include "${CMAKE_SOURCE_DIR}/src/runtime/switch/include")
    target_include_directories(plume BEFORE PUBLIC "${_scars_switch_include}")
    target_include_directories(rt64 BEFORE PRIVATE "${_scars_switch_include}")

    # Replace RT64's desktop window implementation (SDL window manager) with
    # the project-owned VI window, the same way the reference port does.
    get_target_property(_scars_rt64_sources rt64 SOURCES)
    list(FILTER _scars_rt64_sources EXCLUDE REGEX "(^|/)rt64_application_window\\.cpp$")
    set_property(TARGET rt64 PROPERTY SOURCES "${_scars_rt64_sources}")
    target_sources(rt64 PRIVATE "${CMAKE_SOURCE_DIR}/src/runtime/switch/switch_rt64_window.cpp")
    target_include_directories(rt64 PRIVATE "${CMAKE_SOURCE_DIR}/src/runtime/switch")
    # newlib has no timegm() declaration; RT64's implot calls it.
    target_compile_options(rt64 PRIVATE
        -include "${CMAKE_SOURCE_DIR}/src/runtime/switch/switch_time_compat.h")
    # RT64 uses the plain signature for its own links.
    target_link_libraries(rt64 nxvk::nxvk)
endif()

# The Windows backend loads DXC beside the executable, and SDL2 comes from
# RT64's bundled mupen64plus deps.
if(WIN32)
    set(SCARS_RT64_DXC_DLLS
        "${SCARS_RT64_DIR}/src/contrib/dxc/bin/x64/dxcompiler.dll"
        "${SCARS_RT64_DIR}/src/contrib/dxc/bin/x64/dxil.dll")
    set(SCARS_RT64_SDL2_DIR "${SCARS_RT64_DIR}/src/contrib/mupen64plus-win32-deps/SDL2-2.26.3")
endif()
