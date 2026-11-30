# SPDX-License-Identifier: MPL-2.0
cmake_minimum_required(VERSION 3.14)
project(P96Modes LANGUAGES C VERSION 1.0)

add_executable(P96Modes src/main.c src/timing.c)
target_compile_options(P96Modes PRIVATE -mcrt=nix20 -Os -Wall -Wextra -Werror)
target_link_options(P96Modes PRIVATE -mcrt=nix20 -s)

install(TARGETS P96Modes RUNTIME DESTINATION C)
