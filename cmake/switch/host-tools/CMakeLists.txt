# Host-native build of RT64's file_to_c shader-embedding tool.
#
cmake_minimum_required(VERSION 3.20)
project(scars_host_file_to_c LANGUAGES CXX)

# RT64 embeds compiled shaders with this executable at build time. A Switch
# build would otherwise compile it for aarch64 and then try to run it on the
# build host. cmake/SwitchPlatform.cmake configures this project with the
# default host generator and passes the result to RT64 as an imported target.
if(NOT SCARS_FILE_TO_C_SOURCE)
    message(FATAL_ERROR "SCARS_FILE_TO_C_SOURCE must point at RT64's file_to_c.cpp")
endif()

add_executable(file_to_c "${SCARS_FILE_TO_C_SOURCE}")
set_target_properties(file_to_c PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF)
