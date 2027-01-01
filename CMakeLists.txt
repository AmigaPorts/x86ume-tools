cmake_minimum_required(VERSION 3.14.0)
project(Emu68-tools VERSION 26.1.0)

# Preserve the language version used by the original cross-toolchain.
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_subdirectory(devicetree.resource)
set(PC_INTERRUPT_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/interrupt.library")

add_subdirectory(apic.intc)
add_subdirectory(pcie.library)
add_subdirectory(i2c.library)
add_subdirectory(PS2Input)
add_subdirectory(HIDI2CInput)
add_subdirectory(timer.device)
add_subdirectory(sata.device)
add_subdirectory(virtionet.device)

if(AMIGAOS4)
    set(VIRTIOGPU_OS4_CARD ON)
else()
    add_subdirectory(rtg3d.library)
endif()
add_subdirectory(virtiogfx.card)
add_subdirectory(intelgfx.card)

if(AMIGAOS4)
    add_subdirectory(rondoval/xhci/xhci.usbhcd)
    add_subdirectory(nvidia.card EXCLUDE_FROM_ALL)
    add_subdirectory(tests/os4 EXCLUDE_FROM_ALL)

    add_custom_target(Emu68-tools ALL
        DEPENDS
            devicetree.resource.kmod
            interrupt.library.kmod
            apic.intc.kmod
            pcie.library.kmod
            i2c.library
            PS2Input
            HIDI2CInput
            xhci.usbhcd
            intelgfx.card
            hpet.timer.kmod
            sata.device.kmod
            virtionet.device
            virtiogfx.card
    )
    return()
endif()

add_subdirectory(cma.resource)
add_subdirectory(mailbox.resource)
add_subdirectory(powerpc.library)
add_subdirectory(unicam.resource)

# The current ROM supplies GIC400. Keep the standalone driver available for older ROMs.
option(EMU68_BUILD_GIC400_LIBRARY "Build the legacy GIC400 driver instead of the ROM SDK" OFF)
if(EMU68_BUILD_GIC400_LIBRARY)
    add_subdirectory(gic400.library)
else()
    add_subdirectory(sdk/gic400.library)
endif()

add_subdirectory(EmuControl)
add_subdirectory(MakeMMUConfig)
add_subdirectory(FPUTest)
add_subdirectory(VideoCore.card)
add_subdirectory(WiFiPi.device)
add_subdirectory(BinaryContribs)
add_subdirectory(Emu68Contribs)

add_subdirectory(common)
add_subdirectory(tests/m68k EXCLUDE_FROM_ALL)
add_subdirectory(SetClockI2C)
add_subdirectory(vesa-graphics.card)
add_subdirectory(nvidia.card)
add_subdirectory(hdaudio.audio)
add_subdirectory(intelhd.audio)
add_subdirectory(ogles2.library)
add_subdirectory(ogles3.library)
add_subdirectory(matrox.card)
add_subdirectory(P96Modes)
add_subdirectory(bcm5720.device)
add_subdirectory(intelgigabit.device)
add_subdirectory(draco.resource)
add_subdirectory(dracomouse.resource)
add_subdirectory(cia.resource)
add_subdirectory(battclock.resource)
add_subdirectory(graphics.library)
add_subdirectory(Emu68rom)

add_subdirectory(AROSBootstrap)
add_subdirectory(Emu68BootMenu)
add_subdirectory(Emu68BootOS4)

# Poseidon and xHCI have their own root projects and a different toolchain.
# Build tools/rondoval separately; the emulator's PC_ROM_USB option invokes it.

add_custom_target(Emu68-tools ALL
    DEPENDS
        devicetree.resource
        cma.resource_header
        powerpc.library_header
        $<$<BOOL:${EMU68_BUILD_GIC400_LIBRARY}>:gic400.library>
        mailbox.resource
        unicam.resource
        i2c.library
        PS2Input
        HIDI2CInput
        MakeMMUConfig
        SetClockI2C
        P96Modes
        Emu68BootMenu
        Emu68BootOS4
        hdaudio.audio
        intelhd.audio
        VideoCore.card
        virtiogfx.card
        WiFiPi.device
        FPUTest
        EmuControl
        graphics.library_header
        pcie.library_header
        rtg3d.library
        interrupt.library_header
        apic.intc_header
        draco.resource_header
        dracomouse.resource_header
        cia.resource_header
        timer.device_header
        battclock.resource_header
        bootstrap_modules_rom_header
        vesa-graphics.card_header
        sata.device_header
        pc_emu68rom_header
)

configure_file(Emu68-tools.readme.in Emu68-tools.readme @ONLY)
install(FILES ${CMAKE_BINARY_DIR}/Emu68-tools.readme DESTINATION .)
