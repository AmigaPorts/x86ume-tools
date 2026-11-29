# SPDX-License-Identifier: MPL-2.0
cmake_minimum_required(VERSION 3.14)
project(Emu68-usb-rom LANGUAGES NONE)

include(ExternalProject)
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/bin2h.cmake")
find_program(PYTHON3 python3 REQUIRED)

# Keep each upstream project at its own CMake root, without source changes.
set(DRIVER_STACK_SOURCE_DIR "" CACHE PATH "Existing unchanged emu68-driver-stack checkout")
if(DRIVER_STACK_SOURCE_DIR)
    set(STACK_SOURCE SOURCE_DIR "${DRIVER_STACK_SOURCE_DIR}")
else()
    set(STACK_SOURCE
        GIT_REPOSITORY https://github.com/rondoval/emu68-driver-stack.git
        GIT_TAG 2c8215c7e73f0e6edd7a9d5b8b270e6f9715010d
        UPDATE_DISCONNECTED TRUE)
endif()

set(STACK_PREFIX "${CMAKE_CURRENT_BINARY_DIR}/sdk")
ExternalProject_Add(usb-driver-stack
    ${STACK_SOURCE}
    CMAKE_ARGS
        "-DEMU68_XHCI_CONTEXT_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/xhci"
        "-DCMAKE_INSTALL_PREFIX=${STACK_PREFIX}"
        -DM68K_CPU=68040 -DM68K_FPU=hard -DM68K_CRT=nix20
        -DEMU68_FORCE_LVO_CACHE_OPS=ON
        -DEMU68_DEBUG_BACKEND=off -DEMU68_TIER=off
    BUILD_COMMAND ${CMAKE_COMMAND} --build <BINARY_DIR> --target emu68-xhci-driver-context
    BUILD_ALWAYS TRUE
    BUILD_BYPRODUCTS "${STACK_PREFIX}/DEVS/USBHardware/xhci.device"
    INSTALL_COMMAND "")

set(POSEIDON_BINARY_DIR "${CMAKE_CURRENT_BINARY_DIR}/poseidon-build")
set(POSEIDON_MODULES
    poseidon.library/poseidon.library
    romstartup/usbromstart
    classes/hub/hub.class
    classes/hubss/hubss.class
    classes/hid/hid.class
    classes/bootkeyboard/bootkeyboard.class
    classes/bootmouse/bootmouse.class
    classes/massstorage/massstorage.class)
set(POSEIDON_BINARIES)
foreach(module IN LISTS POSEIDON_MODULES)
    list(APPEND POSEIDON_BINARIES "${POSEIDON_BINARY_DIR}/${module}")
endforeach()
ExternalProject_Add(usb-poseidon
    SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/poseidon"
    BINARY_DIR "${POSEIDON_BINARY_DIR}"
    CMAKE_ARGS
        "-DCMAKE_TOOLCHAIN_FILE=${CMAKE_CURRENT_SOURCE_DIR}/poseidon/cmake/toolchain.cmake"
        "-DCMAKE_INSTALL_PREFIX=${CMAKE_CURRENT_BINARY_DIR}/poseidon-install"
        "-DMUI_INCLUDE_DIR=$ENV{MUI_INCLUDE_DIR}"
        "-DSANA2_INCLUDE_DIR=$ENV{SANA2_INCLUDE_DIR}"
        -DM68K_CPU=68040 -DM68K_FPU=hard -DM68K_CRT=nix20
        -DPOSEIDON_DEBUG_BACKEND=off
    BUILD_COMMAND ${CMAKE_COMMAND} --build <BINARY_DIR> --target
        poseidon_library usbromstart hub_class hubss_class hid_class
        bootkeyboard_class bootmouse_class massstorage_class
        COMMAND ${PYTHON3} "${CMAKE_CURRENT_SOURCE_DIR}/poseidon/scripts/check-mui38.py"
    BUILD_ALWAYS TRUE
    BUILD_BYPRODUCTS ${POSEIDON_BINARIES}
    INSTALL_COMMAND "")

# These are independent HUNK modules, not libraries linked with Emu68.
foreach(module IN LISTS POSEIDON_MODULES)
    get_filename_component(name "${module}" NAME)
    add_executable(${name} IMPORTED)
    set_property(TARGET ${name} PROPERTY IMPORTED_LOCATION "${POSEIDON_BINARY_DIR}/${module}")
    add_dependencies(${name} usb-poseidon)
    bin_to_header(${name})
endforeach()
add_executable(xhci.device IMPORTED)
set_property(TARGET xhci.device PROPERTY IMPORTED_LOCATION "${STACK_PREFIX}/DEVS/USBHardware/xhci.device")
add_dependencies(xhci.device usb-driver-stack)
bin_to_header(xhci.device)

file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/licenses/poseidon"
    "${CMAKE_CURRENT_BINARY_DIR}/licenses/xhci")
configure_file(poseidon/LICENSE licenses/poseidon/LICENSE COPYONLY)
configure_file(poseidon/LEGAL licenses/poseidon/LEGAL COPYONLY)
configure_file(poseidon/classes/massstorage/mounter/README.md
    licenses/poseidon/mounter-README.md COPYONLY)
configure_file(xhci/LICENSE licenses/xhci/LICENSE COPYONLY)
ExternalProject_Get_Property(usb-driver-stack SOURCE_DIR)
add_custom_target(usb_licenses ALL
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${SOURCE_DIR}/components/emu68-common/LICENSE"
        "${CMAKE_CURRENT_BINARY_DIR}/licenses/xhci/emu68-common-LICENSE"
    DEPENDS usb-driver-stack
    VERBATIM)
