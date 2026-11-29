# Plume is an RT64 child. Select the shader compiler for the BUILD HOST, not
# the Switch CPU. This file is included by plume's project() call through
# CMAKE_PROJECT_plume_INCLUDE, so PARENT_SCOPE is RT64's directory scope where
# its shader functions are defined.
#
# PROJECT_SOURCE_DIR here is <rt64>/src/contrib/plume; walk back to the RT64
# root so the bundled DXC is found.
get_filename_component(_scars_rt64_root "${PROJECT_SOURCE_DIR}/../../.." ABSOLUTE)

if(CMAKE_HOST_WIN32)
    set(DXC "${_scars_rt64_root}/src/contrib/dxc/bin/x64/dxc.exe" PARENT_SCOPE)
elseif(CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64)$")
    set(DXC "LD_LIBRARY_PATH=${_scars_rt64_root}/src/contrib/dxc/lib/x64"
        "${_scars_rt64_root}/src/contrib/dxc/bin/x64/dxc-linux" PARENT_SCOPE)
else()
    message(FATAL_ERROR "Switch host shader tools have not been qualified on this host.")
endif()
