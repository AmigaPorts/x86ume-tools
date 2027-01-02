# SPDX-License-Identifier: MPL-2.0
cmake_minimum_required(VERSION 3.14)
project(ppc_vblank LANGUAGES C)

# The 68k build alone still builds PPCVBlank. For PPCPaula, first build this
# directory with the OS4 toolchain, then pass that build as PPC_PAULA_DIR.
set(PPC_PAULA_DIR "" CACHE PATH "Directory containing the PPC build's PaulaSample.h")
set(powerpc "${CMAKE_CURRENT_SOURCE_DIR}/../../powerpc.library")

if(AMIGAOS4)
    include("${powerpc}/cmake/bin2h.cmake")
    add_executable(PaulaSample sample.c)
    target_compile_options(PaulaSample PRIVATE -O2 -Wall -Wextra -Werror -ffreestanding -fno-pic -msdata=none)
    target_link_options(PaulaSample PRIVATE -nostdlib -nostartfiles -Wl,-e,checkLevel,-Ttext,0)
    add_custom_command(TARGET PaulaSample POST_BUILD
        COMMAND ${CMAKE_OBJCOPY} -O binary -j .text "$<TARGET_FILE:PaulaSample>"
        VERBATIM)
    bin_to_header(PaulaSample)
else()
    function(ppc_test name source)
        add_executable(${name} "${source}")
        target_include_directories(${name} PRIVATE "${powerpc}/include")
        target_compile_options(${name} PRIVATE -m68020 -O2 -Wall -Wextra -Werror)
        target_link_options(${name} PRIVATE -m68020 -s)
    endfunction()

    ppc_test(PPCVBlank vblank.c)
    if(PPC_PAULA_DIR)
        ppc_test(PPCPaula paula.c)
        target_include_directories(PPCPaula PRIVATE "${PPC_PAULA_DIR}")
    endif()
endif()
