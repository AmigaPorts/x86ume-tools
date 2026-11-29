# Emu68 board ROM, derived from Michal Schulz's MPL-2.0 Emu68-tools project.
cmake_minimum_required(VERSION 3.14.0)
project(Emu68rom VERSION 1.0.0)
include(cmake/verstring.cmake)
get_verstring(VERSTRING)

option(EMU68_BOARD_RESIDENTS "Publish PC board modules through Exec's reset-persistent Resident list" OFF)
add_executable(pc_emu68rom src/main.c src/init.c)
if(EMU68_BOARD_RESIDENTS)
    target_sources(pc_emu68rom PRIVATE src/residents.c)
    target_compile_definitions(pc_emu68rom PRIVATE EMU68_BOARD_RESIDENTS)
endif()
target_compile_options(pc_emu68rom PRIVATE -Os -m68040 -msmall-code -mpcrel -mregparm=4 -fomit-frame-pointer)
set_source_files_properties(src/main.c PROPERTIES COMPILE_FLAGS -mno-pcrel)
target_compile_definitions(pc_emu68rom PRIVATE
    VERSION_STRING="${VERSTRING}")
target_link_options(pc_emu68rom PRIVATE -ffreestanding -nostdlib -nostartfiles
    -Wl,-e_rom_start "-Wl,-T${CMAKE_CURRENT_SOURCE_DIR}/ldscript.lds")
set_property(TARGET pc_emu68rom PROPERTY LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ldscript.lds")
include(cmake/bin2h.cmake)
bin_to_header(pc_emu68rom)
