# SPDX-License-Identifier: MPL-2.0
cmake_minimum_required(VERSION 3.14)
project(ppc_vblank LANGUAGES C)

# Build with the m68k-amigaos toolchain, independently of the PC drivers.
add_executable(PPCVBlank vblank.c)
target_include_directories(PPCVBlank PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../powerpc.library/include")
target_compile_options(PPCVBlank PRIVATE -m68020 -O2 -Wall -Wextra -Werror)
target_link_options(PPCVBlank PRIVATE -m68020 -s)
