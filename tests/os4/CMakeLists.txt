# SPDX-License-Identifier: MPL-2.0
# Build the driver tests as AmigaOS 4 programs. Each one supplies its own
# simulated hardware and Exec interfaces.
add_custom_target(os4-tests)

function(os4_test target driver test)
    set(source "${PROJECT_SOURCE_DIR}/${driver}")
    set(program "${source}/tests/os4_${test}.c")

    add_executable(${target} "${program}")
    set_source_files_properties("${program}" PROPERTIES COMPILE_OPTIONS -Wextra)
    target_include_directories(${target} PRIVATE "${source}/include/private")
    target_compile_options(${target} PRIVATE -mcrt=newlib -O2 -Wall -Werror)
    target_link_options(${target} PRIVATE -mcrt=newlib)
    target_link_libraries(${target} PRIVATE ${ARGN})
    add_dependencies(os4-tests ${target})
endfunction()

os4_test(apic_test apic.intc apic interrupt_controller apic)

foreach(test board pci)
    os4_test(nvidia_${test} nvidia.card ${test}_test nvidia_gm206)
    target_include_directories(nvidia_${test} PRIVATE "${PROJECT_SOURCE_DIR}/nvidia.card/include")
endforeach()

# PCI uses the shared v2 SDK. HPET still needs the controller's v1 methods.
foreach(test config_mapping control dma state)
    os4_test(pcie_${test} pcie.library ${test} pcie_catalog pcie devicetree interrupt)
endforeach()
target_link_options(pcie_control PRIVATE -Wl,--wrap=readConfig,--wrap=writeConfig)

foreach(test clock schedule)
    os4_test(timer_${test} timer.device ${test} timer_hardware devicetree apic)
endforeach()

foreach(test controller port requests transfer)
    os4_test(sata_${test} sata.device ${test} sata_media pcie)
endforeach()

foreach(test board dma pci)
    os4_test(virtiogfx_${test} virtiogfx.card ${test} virtiogfx_core pcie)
    target_include_directories(virtiogfx_${test} PRIVATE "${PROJECT_SOURCE_DIR}/virtiogfx.card/include/internal")
endforeach()

# These two modules compile their sources directly into the resident.
set(tree "${PROJECT_SOURCE_DIR}/devicetree.resource")
get_directory_property(queries DIRECTORY "${tree}" DEFINITION query_sources)
list(TRANSFORM queries PREPEND "${tree}/")
os4_test(devicetree_test devicetree.resource tree devicetree)
target_include_directories(devicetree_test PRIVATE "${tree}/src/os4" "${tree}/src")
target_sources(devicetree_test PRIVATE "${tree}/src/os4/tree.c" ${queries})

set(net "${PROJECT_SOURCE_DIR}/virtionet.device/src")
foreach(test callbacks rings)
    os4_test(virtionet_${test} virtionet.device ${test} pcie)
    target_compile_definitions(virtionet_${test} PRIVATE __USE_INLINE__ __NOGLOBALIFACE__ __USE_OLD_TIMEVAL__)
endforeach()
target_sources(virtionet_callbacks PRIVATE "${net}/os4/callbacks.c")
target_sources(virtionet_rings PRIVATE "${net}/transport.c" "${net}/hardware.c")

# Run separately on a PC booted with the split interrupt modules. The v1
# and v2 SDKs define incompatible types under the same header names.
add_library(interrupt_legacy OBJECT interrupt_legacy.c)
target_link_libraries(interrupt_legacy PRIVATE apic)
add_executable(interrupt_live interrupt_live.c $<TARGET_OBJECTS:interrupt_legacy>)
target_link_libraries(interrupt_live PRIVATE interrupt)
foreach(target interrupt_live interrupt_legacy)
    target_compile_options(${target} PRIVATE -mcrt=newlib -O2 -Wall -Wextra -Werror)
endforeach()
target_link_options(interrupt_live PRIVATE -mcrt=newlib)
