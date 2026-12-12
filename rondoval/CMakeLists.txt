# SPDX-License-Identifier: MPL-2.0
cmake_minimum_required(VERSION 3.14)
project(Emu68-usb-rom LANGUAGES NONE)

include(ExternalProject)
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/bin2h.cmake")
find_program(PYTHON3 python3 REQUIRED)

set(USB_STACK_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/poseidon" CACHE PATH "USB stack sources")
set(USB_XHCI_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/xhci" CACHE PATH "xHCI guest driver sources")
if(EXISTS "${USB_STACK_SOURCE_DIR}/neptune.library/CMakeLists.txt")
    set(USB_STACK_NAME neptune)
    set(USB_CLASS_SUFFIX usbclass)
    set(USB_DEBUG_ARG -DNEPTUNE_DEBUG_BACKEND=off)
    set(USB_STACK_FPU soft)
else()
    set(USB_STACK_NAME poseidon)
    set(USB_CLASS_SUFFIX class)
    set(USB_DEBUG_ARG -DPOSEIDON_DEBUG_BACKEND=off)
    set(USB_STACK_FPU hard)
endif()

# Keep each upstream project at its own CMake root, without source changes.
set(DRIVER_STACK_SOURCE_DIR "" CACHE PATH "Existing unchanged emu68-driver-stack checkout")
if(DRIVER_STACK_SOURCE_DIR)
    set(STACK_SOURCE SOURCE_DIR "${DRIVER_STACK_SOURCE_DIR}")
else()
    set(STACK_SOURCE
        GIT_REPOSITORY https://github.com/rondoval/emu68-driver-stack.git
        GIT_TAG b8a7209f9db23095bc74684be26ad96dd5a499ae
        UPDATE_DISCONNECTED TRUE)
endif()

set(STACK_PREFIX "${CMAKE_CURRENT_BINARY_DIR}/sdk")
ExternalProject_Add(usb-driver-stack
    ${STACK_SOURCE}
    CMAKE_ARGS
        "-DEMU68_XHCI_CONTEXT_SOURCE_DIR=${USB_XHCI_SOURCE_DIR}"
        "-DCMAKE_INSTALL_PREFIX=${STACK_PREFIX}"
        -DM68K_CPU=68040 -DM68K_FPU=hard -DM68K_CRT=nix20
        -DEMU68_FORCE_LVO_CACHE_OPS=ON
        -DEMU68_DEBUG_BACKEND=off -DEMU68_TIER=off
    BUILD_COMMAND ${CMAKE_COMMAND} --build <BINARY_DIR> --target emu68-xhci-driver-context
    BUILD_ALWAYS TRUE
    BUILD_BYPRODUCTS "${STACK_PREFIX}/DEVS/USBHardware/xhci.device"
    INSTALL_COMMAND "")

set(USB_STACK_BINARY_DIR "${CMAKE_CURRENT_BINARY_DIR}/${USB_STACK_NAME}-build")
set(USB_STACK_MODULES
    ${USB_STACK_NAME}.library/${USB_STACK_NAME}.library
    romstartup/usbromstart
    classes/hub/hub.${USB_CLASS_SUFFIX}
    classes/hubss/hubss.${USB_CLASS_SUFFIX}
    classes/hid/hid.${USB_CLASS_SUFFIX}
    classes/bootkeyboard/bootkeyboard.${USB_CLASS_SUFFIX}
    classes/bootmouse/bootmouse.${USB_CLASS_SUFFIX}
    classes/massstorage/massstorage.${USB_CLASS_SUFFIX})
set(USB_STACK_BINARIES)
foreach(module IN LISTS USB_STACK_MODULES)
    list(APPEND USB_STACK_BINARIES "${USB_STACK_BINARY_DIR}/${module}")
endforeach()
ExternalProject_Add(usb-poseidon
    SOURCE_DIR "${USB_STACK_SOURCE_DIR}"
    BINARY_DIR "${USB_STACK_BINARY_DIR}"
    CMAKE_ARGS
        "-DCMAKE_TOOLCHAIN_FILE=${USB_STACK_SOURCE_DIR}/cmake/toolchain.cmake"
        "-DCMAKE_INSTALL_PREFIX=${CMAKE_CURRENT_BINARY_DIR}/${USB_STACK_NAME}-install"
        "-DMUI_INCLUDE_DIR=$ENV{MUI_INCLUDE_DIR}"
        "-DSANA2_INCLUDE_DIR=$ENV{SANA2_INCLUDE_DIR}"
        -DM68K_CPU=68040 -DM68K_FPU=${USB_STACK_FPU} -DM68K_CRT=nix20
        ${USB_DEBUG_ARG}
    BUILD_COMMAND ${CMAKE_COMMAND} --build <BINARY_DIR> --target
        ${USB_STACK_NAME}_library usbromstart hub_class hubss_class hid_class
        bootkeyboard_class bootmouse_class massstorage_class
        COMMAND ${PYTHON3} "${USB_STACK_SOURCE_DIR}/scripts/check-mui38.py"
    BUILD_ALWAYS TRUE
    BUILD_BYPRODUCTS ${USB_STACK_BINARIES}
    INSTALL_COMMAND "")

# These are independent HUNK modules, not libraries linked with Emu68.
foreach(module IN LISTS USB_STACK_MODULES)
    get_filename_component(name "${module}" NAME)
    add_executable(${name} IMPORTED)
    set_property(TARGET ${name} PROPERTY IMPORTED_LOCATION "${USB_STACK_BINARY_DIR}/${module}")
    add_dependencies(${name} usb-poseidon)
    bin_to_header(${name})
endforeach()
add_executable(xhci.device IMPORTED)
set_property(TARGET xhci.device PROPERTY IMPORTED_LOCATION "${STACK_PREFIX}/DEVS/USBHardware/xhci.device")
add_dependencies(xhci.device usb-driver-stack)
bin_to_header(xhci.device)

file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/licenses/${USB_STACK_NAME}"
    "${CMAKE_CURRENT_BINARY_DIR}/licenses/xhci")
configure_file("${USB_STACK_SOURCE_DIR}/LICENSE" "licenses/${USB_STACK_NAME}/LICENSE" COPYONLY)
configure_file("${USB_STACK_SOURCE_DIR}/LEGAL" "licenses/${USB_STACK_NAME}/LEGAL" COPYONLY)
configure_file("${USB_STACK_SOURCE_DIR}/classes/massstorage/mounter/README.md"
    "licenses/${USB_STACK_NAME}/mounter-README.md" COPYONLY)
if(EXISTS "${USB_STACK_SOURCE_DIR}/classes/massstorage/mounter/LICENSE")
    configure_file("${USB_STACK_SOURCE_DIR}/classes/massstorage/mounter/LICENSE"
        "licenses/${USB_STACK_NAME}/mounter-LICENSE" COPYONLY)
endif()
configure_file("${USB_XHCI_SOURCE_DIR}/LICENSE" licenses/xhci/LICENSE COPYONLY)
ExternalProject_Get_Property(usb-driver-stack SOURCE_DIR)
add_custom_target(usb_licenses ALL
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${SOURCE_DIR}/components/emu68-common/LICENSE"
        "${CMAKE_CURRENT_BINARY_DIR}/licenses/xhci/emu68-common-LICENSE"
    DEPENDS usb-driver-stack
    VERBATIM)
