# Nintendo Switch platform adapters, at the project boundary.
#
# Nothing here patches RT64, N64ModernRuntime or N64Recomp: RT64's own
# RT64_SDL_WINDOW_VULKAN option plus the devkitPro portlibs are enough. This
# file only checks the toolchain assumptions and points CMake at the Switch
# find modules.
if(NOT SCARS_SWITCH)
    return()
endif()

# The runtime throws and catches (ultramodern::thread_terminated) and uses
# std::filesystem/RTTI, so exceptions and RTTI must actually work. Stock Switch
# homebrew templates disable both; assert rather than trust the toolchain.
include(CheckCXXSourceCompiles)
set(CMAKE_REQUIRED_QUIET TRUE)
check_cxx_source_compiles("
struct Boom { };
int main(void) {
    try { throw Boom(); } catch (const Boom &) { return 0; }
    return 1;
}" SCARS_SWITCH_HAS_EXCEPTIONS)
check_cxx_source_compiles("
#include <typeinfo>
struct Poly { virtual ~Poly() { } };
int main(void) {
    Poly value;
    return typeid(value).name() != nullptr ? 0 : 1;
}" SCARS_SWITCH_HAS_RTTI)
unset(CMAKE_REQUIRED_QUIET)
if(NOT SCARS_SWITCH_HAS_EXCEPTIONS)
    message(FATAL_ERROR "The Switch toolchain must compile C++ exceptions (do not pass -fno-exceptions).")
endif()
if(NOT SCARS_SWITCH_HAS_RTTI)
    message(FATAL_ERROR "The Switch toolchain must preserve C++ RTTI (do not pass -fno-rtti).")
endif()

# newlib hides POSIX/GNU declarations under strict -std=c++20 unless _GNU_SOURCE
# is set; N64ModernRuntime's vendored fmt/miniz call fileno/fdopen/putc_unlocked.
add_compile_definitions(_GNU_SOURCE)

# devkitA64 newlib ships neither <dlfcn.h> nor <sys/mman.h>. Pinned third-party
# code (volk, sljit) includes them unconditionally, so put the project stubs in
# front of the sysroot for every target.
include_directories(BEFORE "${CMAKE_SOURCE_DIR}/src/runtime/switch/include")

# Switch find modules (SDL2, nxvk), mirroring dkr-n64recomp.
list(PREPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/switch")

# devkitPro's toolchain prefers config packages and its switch SDL2 config
# package hard-codes /opt/devkitpro. Resolve the portlib through the project
# module instead (RT64's own find_package is patched to do the same).
find_package(SDL2 REQUIRED MODULE)
find_package(NXVK REQUIRED)

# RT64 picks DXC from the *target* processor; the shader compiler runs on the
# build host. This hook is included by plume's project() call, inside RT64's
# directory scope, and replaces DXC with the host binary.
set(CMAKE_PROJECT_plume_INCLUDE "${CMAKE_CURRENT_LIST_DIR}/switch/HostShaders.cmake")

# RT64 embeds its compiled shaders with file_to_c, a host-native tool. Build it
# once with the default host generator and let RT64 import it (the reference
# port's IOS/switch path) instead of running a cross-compiled copy.
set(SCARS_HOST_FILE_TO_C "" CACHE FILEPATH "Host-native RT64 file_to_c executable")
if(NOT EXISTS "${SCARS_HOST_FILE_TO_C}")
    set(_scars_rt64_source "${SCARS_RT64_DIR}")
    if(NOT _scars_rt64_source)
        set(_scars_rt64_source "${CMAKE_SOURCE_DIR}/thirdparty/rt64")
    endif()
    set(_scars_host_tools "${CMAKE_BINARY_DIR}/switch-host-tools")
    if(CMAKE_HOST_WIN32)
        set(_scars_file_to_c "${_scars_host_tools}/Release/file_to_c.exe")
    else()
        set(_scars_file_to_c "${_scars_host_tools}/file_to_c")
    endif()
    message(STATUS "Switch: building host file_to_c in ${_scars_host_tools}")
    execute_process(
        COMMAND "${CMAKE_COMMAND}"
                -S "${CMAKE_CURRENT_LIST_DIR}/switch/host-tools"
                -B "${_scars_host_tools}"
                -DSCARS_FILE_TO_C_SOURCE=${_scars_rt64_source}/src/tools/file_to_c/file_to_c.cpp
                -DCMAKE_BUILD_TYPE=Release
        RESULT_VARIABLE _scars_host_configure
        OUTPUT_VARIABLE _scars_host_output
        ERROR_VARIABLE _scars_host_output)
    if(NOT _scars_host_configure EQUAL 0)
        message(FATAL_ERROR "The host file_to_c configure failed:\n${_scars_host_output}")
    endif()
    execute_process(
        COMMAND "${CMAKE_COMMAND}" --build "${_scars_host_tools}" --config Release
        RESULT_VARIABLE _scars_host_build
        OUTPUT_VARIABLE _scars_host_output
        ERROR_VARIABLE _scars_host_output)
    if(NOT _scars_host_build EQUAL 0 OR NOT EXISTS "${_scars_file_to_c}")
        message(FATAL_ERROR "The host file_to_c build failed:\n${_scars_host_output}")
    endif()
    set(SCARS_HOST_FILE_TO_C "${_scars_file_to_c}" CACHE FILEPATH
        "Host-native RT64 file_to_c executable" FORCE)
endif()

# RT64's nativefiledialog-extended dependency has no Horizon backend; the
# project supplies a C stub that reports the gated feature.
set(SCARS_SWITCH_NFD_SOURCE "${CMAKE_SOURCE_DIR}/src/runtime/switch/switch_file_dialog.cpp"
    CACHE FILEPATH "Switch nativefiledialog stub source")

# RT64's Vulkan backend is loaded through volk at runtime; nxvk supplies the
# console's libvulkan. Linking the interface target keeps the import library and
# any required link options in the executable.
set(SCARS_SWITCH_LINK_LIBS nxvk::nxvk CACHE INTERNAL "Switch-specific link libraries")

# The desktop launcher/config UI is not part of this target.
set(SCARS_RENDERER_SDL_RT64 ON CACHE BOOL "SDL2 + RT64 renderer" FORCE)
