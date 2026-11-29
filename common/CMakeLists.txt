# SPDX-License-Identifier: MPL-2.0
cmake_minimum_required(VERSION 3.14.0)
project(AmigaCommon C)

# Obtain the resource's public SDK from the same source build as the module.
if(NOT TARGET devicetree)
    add_subdirectory(../devicetree.resource "${CMAKE_CURRENT_BINARY_DIR}/devicetree.resource")
endif()

add_library(amiga_common STATIC src/devicetree_address.c src/devicetree_interrupt.c)
target_include_directories(amiga_common PUBLIC include)
target_link_libraries(amiga_common PUBLIC devicetree)
target_compile_options(amiga_common PRIVATE -m68040 -O2 -fomit-frame-pointer
    -ffreestanding -fno-builtin -fno-common -Wall -Wextra -Werror)
