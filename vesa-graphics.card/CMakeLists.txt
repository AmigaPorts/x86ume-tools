# SPDX-License-Identifier: MPL-2.0
cmake_minimum_required(VERSION 3.14.0)
project(vesa-graphics VERSION 1.0 LANGUAGES C)

include(cmake/verstring.cmake)
include(cmake/bin2h.cmake)
get_verstring(VERSTRING)

if(NOT TARGET amiga_framebuffer)
    add_subdirectory(../common/framebuffer "${CMAKE_CURRENT_BINARY_DIR}/framebuffer")
endif()

if(NOT TARGET pcie)
    add_subdirectory(../pcie.library "${CMAKE_CURRENT_BINARY_DIR}/pcie.library" EXCLUDE_FROM_ALL)
endif()

add_library(vesa_graphics OBJECT src/pci.c src/format.c src/present.c src/scanout.c
    src/card_display.c src/card_framebuffer.c src/card_capabilities.c)
target_link_libraries(vesa_graphics PUBLIC amiga_framebuffer pcie)
target_compile_options(vesa_graphics PRIVATE -Os -m68040 -fomit-frame-pointer
    -ffreestanding -fno-builtin -fno-common -Wall -Wextra -Werror)

add_executable(vesa-graphics.card src/main.c src/end.c)
target_compile_definitions(vesa-graphics.card PRIVATE VERSION_STRING="${VERSTRING}")
target_compile_options(vesa-graphics.card PRIVATE -Os -m68040 -fomit-frame-pointer
    -ffreestanding -fno-builtin -fno-common -Wall -Wextra -Werror)
target_link_options(vesa-graphics.card PRIVATE -nostdlib -nostartfiles -Wl,-e,__start
    "-Wl,-Map,${CMAKE_CURRENT_BINARY_DIR}/vesa-graphics.card.map")
target_link_libraries(vesa-graphics.card PRIVATE vesa_graphics amiga_common pcie)
bin_to_header(vesa-graphics.card)
install(PROGRAMS ${CMAKE_CURRENT_BINARY_DIR}/vesa-graphics.card DESTINATION Libs/Picasso96)
