# SPDX-License-Identifier: MPL-2.0
cmake_minimum_required(VERSION 3.14.0)
project(AmigaFramebuffer C)

if(NOT TARGET amiga_common)
    add_subdirectory(.. "${CMAKE_CURRENT_BINARY_DIR}/common")
endif()

# Firmware framebuffer discovery shared by native graphics and the P96 card.
# This client library uses only the public devicetree.resource interface.
add_library(amiga_framebuffer STATIC src/framebuffer.c)
target_include_directories(amiga_framebuffer PUBLIC include)
target_link_libraries(amiga_framebuffer PUBLIC amiga_common)
target_compile_options(amiga_framebuffer PRIVATE -m68040 -O2 -fomit-frame-pointer
    -ffreestanding -fno-builtin -fno-common -Wall -Wextra -Werror)
