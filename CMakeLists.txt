# pico-coco3 — one source tree, two targets (CoCo §6):
#   - the UF2 for the PicoCalc (default)
#   - a host test build that compiles src/core/ with the system compiler
#     and no Pico SDK, behind -DPICO_COCO3_HOST=ON, run under CTest.
#
# The core building clean under -Wall -Wextra -Werror on both toolchains
# is the mechanism that keeps SDK dependencies from leaking downwards
# (EL §2.1).

cmake_minimum_required(VERSION 3.18)

option(PICO_COCO3_HOST "Build the portable core and its host tests, with no Pico SDK" OFF)

# Every fixed capacity lives in src/core/config.h; nothing here duplicates one.
set(PICO_COCO3_CORE_SOURCES
    src/core/mc6809.c
    src/core/hd6309.c
    src/core/mc6821.c
    src/core/gime.c
    src/core/coco3.c
    src/core/bus.c
    src/core/video.c
    src/core/gime_font.c
    src/core/keymatrix.c
    src/core/keymap_picocalc.c
    src/core/keylayout.c
    src/core/composite.c
    src/core/panel.c
    src/core/shot.c
    src/core/sha1.c
    src/core/cart.c
    src/core/smartwatch.c
    src/core/acia6551.c
    src/core/ay8912.c
    src/core/sn76489.c
    src/core/sp0256.c
    src/core/tms7000.c
    src/core/ssc.c
    src/core/sym12.c
    src/core/rsdos.c
    src/core/sdc.c
    src/core/sdcname.c
    src/core/wd1793.c
    src/core/mfmdisk.c
    src/core/jvc.c
    src/core/dskimg.c
    src/core/sdf.c
    src/core/pcm.c
    src/core/drivesnd.c
    src/core/settings.c
    src/core/dirlist.c
    src/core/snapshot.c
)

set(PICO_COCO3_WARNINGS -Wall -Wextra -Werror)

# The indexed decoder called rather than inlined into each opcode, as
# pico-coco has it since its M2 gate: 34 KiB of interpreter in SRAM at tier
# 2 against 88, for 6-8 % more host cycles an instruction (CoCo §7.5).
option(PICO_COCO3_IDX_OUTLINE "The CPU's indexed decoder out of line" ON)
if (PICO_COCO3_IDX_OUTLINE)
    set(PICO_COCO3_IDX_OUTLINE_ON 1)
else()
    set(PICO_COCO3_IDX_OUTLINE_ON 0)
endif()

# The core as a library both targets link.
function(pico_coco3_core_library)
    add_library(pico_coco3_core STATIC ${PICO_COCO3_CORE_SOURCES})
    target_include_directories(pico_coco3_core PUBLIC src/core)
    target_link_libraries(pico_coco3_core PUBLIC m)
    target_compile_options(pico_coco3_core PRIVATE ${PICO_COCO3_WARNINGS})
    target_compile_definitions(pico_coco3_core PRIVATE
        PICO_COCO3_IDX_OUTLINE=${PICO_COCO3_IDX_OUTLINE_ON})
endfunction()

# The M2 bench's workloads (CoCo §7.5), shared by the host test and the
# bench firmware. Portable like the core, and the slow path's owner.
function(pico_coco3_bench_library)
    add_library(pico_coco3_bench STATIC src/bench/bench.c)
    target_include_directories(pico_coco3_bench PUBLIC src/bench)
    target_link_libraries(pico_coco3_bench PUBLIC pico_coco3_core)
    target_compile_options(pico_coco3_bench PRIVATE ${PICO_COCO3_WARNINGS})
endfunction()

if (PICO_COCO3_HOST)
    project(pico_coco3_host C)
    set(CMAKE_C_STANDARD 11)
    set(CMAKE_C_STANDARD_REQUIRED ON)
    set(CMAKE_C_EXTENSIONS OFF)

    pico_coco3_core_library()
    pico_coco3_bench_library()

    enable_testing()
    add_subdirectory(test/host)

    # This core's half of the trace diff against XRoar (design.md §6 M2),
    # run by tools/trace/trace-coco3.sh beside XRoar.
    add_executable(coco3-trace tools/trace/coco3-trace.c test/host/guest3.c)
    target_link_libraries(coco3-trace PRIVATE pico_coco3_core)
    target_include_directories(coco3-trace PRIVATE test/host)
    target_compile_options(coco3-trace PRIVATE ${PICO_COCO3_WARNINGS})
    target_compile_definitions(coco3-trace PRIVATE
        PICO_COCO3_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

    # A field of the picture as an image (design.md §6 M4).
    add_executable(coco3-shot tools/coco3-shot.c test/host/guest3.c)
    target_link_libraries(coco3-shot PRIVATE pico_coco3_core)
    target_include_directories(coco3-shot PRIVATE test/host)
    target_compile_options(coco3-shot PRIVATE ${PICO_COCO3_WARNINGS})
    target_compile_definitions(coco3-shot PRIVATE
        PICO_COCO3_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

    # The trace diff on synth-rom.py's stand-in ROM, which needs no image
    # of the owner's: a test where XRoar is built headless in out/xroar
    # (tools/trace/build-xroar.sh), a skip where it is not.
    # On each GIME, the 1987 and the 1986 (design.md §7).
    foreach (gime 1987 1986)
        add_test(NAME test_trace_synth_${gime}
            COMMAND sh -c "[ -x '${CMAKE_CURRENT_SOURCE_DIR}/out/xroar/src/xroar' ] || { echo 'SKIP: no headless XRoar in out/xroar'; exit 77; }; COCO3_TRACE='$<TARGET_FILE:coco3-trace>' '${CMAKE_CURRENT_SOURCE_DIR}/tools/trace/trace-coco3.sh' -gime ${gime} -synth -fields 120 && COCO3_TRACE='$<TARGET_FILE:coco3-trace>' '${CMAKE_CURRENT_SOURCE_DIR}/tools/trace/trace-coco3.sh' -gime ${gime} -synth -cpu 6309 -ram 128 -fields 60")
        set_tests_properties(test_trace_synth_${gime} PROPERTIES SKIP_RETURN_CODE 77)
    endforeach ()
else()
    # One image for the owner's Pimoroni Pico Plus 2 and Plus 2 W: both
    # RP2350B, 16 MB of flash and 8 MB of PSRAM on CS1 at GPIO 47, which
    # this board header declares so that the SDK sets the PSRAM up before
    # main (design.md §5, D3). The W's radio is not used, and the LED pin
    # is pico2's.
    if (NOT DEFINED PICO_BOARD)
        set(PICO_BOARD pimoroni_pico_plus2_rp2350)
    endif()
    if (NOT DEFINED PICO_PLATFORM)
        set(PICO_PLATFORM rp2350)
    endif()

    include(cmake/pico_sdk_import.cmake)

    project(pico_coco3 C CXX ASM)
    set(CMAKE_C_STANDARD 11)
    set(CMAKE_CXX_STANDARD 17)

    pico_sdk_init()

    pico_coco3_core_library()
    pico_coco3_bench_library()

    # The firmware's version, git describe --always --dirty, for the
    # banner. A target that always runs, so it is taken at build time; the
    # header only changes when the text does.
    set(PICO_COCO3_GENERATED ${CMAKE_BINARY_DIR}/generated)
    add_custom_target(pico_coco3_version ALL
        COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_CURRENT_SOURCE_DIR}
                -DOUT=${PICO_COCO3_GENERATED}/pico_coco3_version.h
                -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/version.cmake
        BYPRODUCTS ${PICO_COCO3_GENERATED}/pico_coco3_version.h
        COMMENT "pico-coco3: version from git describe"
        VERBATIM)

    # PICO_COCO3_UART=OFF is the build that ships: nothing on the debug
    # UART. ON, the default, is the development build, which uart-log.sh
    # and flash.sh's checks need (CoCo D7, hardware-notes.md §2.7).
    option(PICO_COCO3_UART "Log over the debug UART (development)" ON)
    if (PICO_COCO3_UART)
        set(PICO_COCO3_UART_ON 1)
    else()
        set(PICO_COCO3_UART_ON 0)
    endif()

    # Which debug UART: 1 is UART1 on GP4/GP5; 0 is UART0 on GP2/GP3
    # through UART_AUX, for a board with a DS3231 on i2c0 at GP4/GP5, as
    # the owner's Plus 2 W has (hardware-notes.md §1.1).
    set(PICO_COCO3_UART_PORT 1 CACHE STRING "Debug UART: 1 = GP4/GP5, 0 = GP2/GP3")
    if (PICO_COCO3_UART_PORT STREQUAL "1")
        set(PICO_COCO3_UART_TX 4)
        set(PICO_COCO3_UART_RX 5)
    elseif (PICO_COCO3_UART_PORT STREQUAL "0")
        set(PICO_COCO3_UART_TX 2)
        set(PICO_COCO3_UART_RX 3)
    else()
        message(FATAL_ERROR "PICO_COCO3_UART_PORT is 0 or 1, not ${PICO_COCO3_UART_PORT}")
    endif()

    # The DS3231 on i2c0 at GP4/GP5, the SmartWatch's time (design.md §6
    # M13): read in a build that leaves those pins free, the release
    # build and the UART0 one, as pico-coco.
    if (NOT PICO_COCO3_UART OR PICO_COCO3_UART_PORT STREQUAL "0")
        set(PICO_COCO3_DS3231_ON 1)
    else()
        set(PICO_COCO3_DS3231_ON 0)
    endif()

    # How much of the core's hot path runs from SRAM (src/core/hot.h). 2,
    # as pico-coco since its M2 gate (CoCo §7.5). A build directory
    # configured before keeps its cached value until it is passed once
    # (hardware-notes.md §9.8).
    set(PICO_COCO3_RAM_TIER 2 CACHE STRING "Hot-code SRAM tier, 0-2 (src/core/hot.h)")
    target_compile_definitions(pico_coco3_core PRIVATE PICO_COCO3_RAM_TIER=${PICO_COCO3_RAM_TIER})

    get_filename_component(PICO_COCO3_TOOLCHAIN_BIN ${CMAKE_C_COMPILER} DIRECTORY)
    find_program(PICO_COCO3_SIZE arm-none-eabi-size HINTS ${PICO_COCO3_TOOLCHAIN_BIN} REQUIRED)

    # What every image shares: the port's include path, the version, the
    # UART, the tier, the clocks, and its size printed on every build.
    function(pico_coco3_firmware target)
        target_sources(${target} PRIVATE src/port/board.c)
        target_include_directories(${target} PRIVATE src/port ${PICO_COCO3_GENERATED})
        target_compile_options(${target} PRIVATE ${PICO_COCO3_WARNINGS})
        add_dependencies(${target} pico_coco3_version)

        # clk_peri does not follow clk_sys by default; the SPI baud and the
        # audio carrier are re-applied in code as well (hardware-notes.md §3).
        target_compile_definitions(${target} PRIVATE
            PICO_COCO3_UART=${PICO_COCO3_UART_ON}
            PICO_COCO3_RAM_TIER=${PICO_COCO3_RAM_TIER}
            PICO_CLOCK_ADJUST_PERI_CLOCK_WITH_SYS_CLOCK=1
            # Core 1 has the whole of SCRATCH_X, which holds nothing else:
            # the menu's card work went past the SDK's 2 KB on the board,
            # 2026-12-05 (design.md §6 M8; hardware-notes.md §2.3).
            PICO_CORE1_STACK_SIZE=0x1000
            # 115200 8-N-1 on the pins chosen above (hardware-notes.md §1.1,
            # §2.7); the SDK picks UART_AUX for GP2/GP3 itself.
            PICO_DEFAULT_UART=${PICO_COCO3_UART_PORT}
            PICO_DEFAULT_UART_TX_PIN=${PICO_COCO3_UART_TX}
            PICO_DEFAULT_UART_RX_PIN=${PICO_COCO3_UART_RX}
        )

        target_link_libraries(${target}
            pico_coco3_core
            pico_stdlib
            pico_unique_id
            hardware_adc
            hardware_clocks
            hardware_psram
            hardware_vreg
            hardware_xip_cache
        )

        pico_enable_stdio_uart(${target} ${PICO_COCO3_UART_ON})
        pico_enable_stdio_usb(${target} 0)

        pico_add_extra_outputs(${target})

        # The image's size on every build (CoCo §6, EL §2.1).
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${PICO_COCO3_SIZE} $<TARGET_FILE:${target}>
            VERBATIM)
    endfunction()

    # FatFs is not in the tree (THIRD-PARTY.md). The SDK carries a copy for
    # TinyUSB, and ff.h includes "ffconf.h" from its own directory, so the
    # files are copied into the build tree beside our src/port/fatfs/ffconf.h
    # rather than compiled in place (which would find TinyUSB's config).
    set(PICO_COCO3_FATFS_SRC ${PICO_SDK_PATH}/lib/tinyusb/lib/fatfs/source)
    set(PICO_COCO3_FATFS_DIR ${CMAKE_BINARY_DIR}/fatfs)
    foreach(f ff.c ff.h ffunicode.c diskio.h)
        if (NOT EXISTS ${PICO_COCO3_FATFS_SRC}/${f})
            message(FATAL_ERROR "pico-coco3: FatFs ${f} not found in ${PICO_COCO3_FATFS_SRC}")
        endif()
        configure_file(${PICO_COCO3_FATFS_SRC}/${f} ${PICO_COCO3_FATFS_DIR}/${f} COPYONLY)
    endforeach()
    configure_file(src/port/fatfs/ffconf.h ${PICO_COCO3_FATFS_DIR}/ffconf.h COPYONLY)

    add_library(pico_coco3_fatfs STATIC
        ${PICO_COCO3_FATFS_DIR}/ff.c
        ${PICO_COCO3_FATFS_DIR}/ffunicode.c
    )
    target_include_directories(pico_coco3_fatfs PUBLIC ${PICO_COCO3_FATFS_DIR})
    # Third-party code: built as it comes, without our -Werror.

    # The emulator (design.md §6 M5): Super Extended BASIC off the card,
    # the picture on the panel, the keyboard, both cores.
    add_executable(pico-coco3
        src/port/main.c
        src/port/core0.c
        src/port/core1.c
        src/port/handoff.c
        src/port/roms.c
        src/port/lcd.c
        src/port/southbridge.c
        src/port/kbd.c
        src/port/log.c
        src/port/sd.c
        src/port/diskio.c
        src/port/storage.c
        src/port/dskio.c
        src/port/sdcio.c
        src/port/audio.c
        src/port/settingsio.c
        src/port/menu.c
        src/port/snapio.c
        src/port/shotio.c
        src/port/carts.c
        src/port/rtc.c
        src/port/piouart.c
        src/port/serial.c
    )
    pico_coco3_firmware(pico-coco3)
    target_compile_definitions(pico-coco3 PRIVATE PICO_COCO3_DS3231=${PICO_COCO3_DS3231_ON})
    # picocalc_shell.h, the menu's Exit to Shell (THIRD-PARTY.md).
    target_include_directories(pico-coco3 SYSTEM PRIVATE third_party/picocalc-shell)
    # OFF is the presenter's control (design.md §6 M5): core 1 takes each
    # frame and gives it back unseen, so core 0's load can be measured
    # with and without the panel's traffic in the same sitting.
    option(PICO_COCO3_PRESENT "Draw the frames on the panel" ON)
    if (PICO_COCO3_PRESENT)
        target_compile_definitions(pico-coco3 PRIVATE PICO_COCO3_PRESENT=1)
    else()
        target_compile_definitions(pico-coco3 PRIVATE PICO_COCO3_PRESENT=0)
    endif()
    # The guest's speed, the cores' load and the sound's gaps since the menu
    # was last left, on the menu's About: for a board with no UART or probe
    # to read them by (design.md §6). Off in the build that ships.
    option(PICO_COCO3_LOAD "Show the load on the About page" OFF)
    if (PICO_COCO3_LOAD)
        target_compile_definitions(pico-coco3 PRIVATE PICO_COCO3_LOAD=1)
    else()
        target_compile_definitions(pico-coco3 PRIVATE PICO_COCO3_LOAD=0)
    endif()
    # Sound on GP26/GP27 and core 0 paced on its queue (design.md §6 M8).
    # OFF paces on the microsecond timer and leaves the PWM alone: the
    # control for audio's cost (EL §6.3).
    option(PICO_COCO3_AUDIO "Sound on GP26/GP27, and pacing on its queue" ON)
    if (PICO_COCO3_AUDIO)
        target_compile_definitions(pico-coco3 PRIVATE PICO_COCO3_AUDIO=1)
    else()
        target_compile_definitions(pico-coco3 PRIVATE PICO_COCO3_AUDIO=0)
    endif()
    # The RS-232 pak has UART0 on GP0/GP1 in every build (design.md §6
    # M14). The UART0 development build's log, which shared it on GP2/GP3,
    # moves to a PIO UART on the same pins (piouart.h); the bench, which
    # has no pak, keeps stdio's UART.
    if (PICO_COCO3_UART AND PICO_COCO3_UART_PORT STREQUAL "0")
        set(PICO_COCO3_LOG_PIO_ON 1)
        pico_enable_stdio_uart(pico-coco3 0)
    else()
        set(PICO_COCO3_LOG_PIO_ON 0)
    endif()
    pico_generate_pio_header(pico-coco3 ${CMAKE_CURRENT_SOURCE_DIR}/src/port/piouart.pio)
    target_compile_definitions(pico-coco3 PRIVATE
        PICO_COCO3_LOG_PIO=${PICO_COCO3_LOG_PIO_ON}
        PICO_COCO3_LOG_TX=${PICO_COCO3_UART_TX}
        PICO_COCO3_LOG_RX=${PICO_COCO3_UART_RX})
    target_link_libraries(pico-coco3
        pico_coco3_fatfs
        pico_multicore
        hardware_dma
        hardware_pio
        hardware_pwm
        hardware_i2c
        hardware_spi
        hardware_uart
    )

    # The M2 bench: the 6809 alone, timed on the basic and mix workloads
    # (CoCo §7.5). One core, no LCD, keyboard or audio.
    add_executable(pico-coco3-bench src/port/bench_main.c)
    pico_coco3_firmware(pico-coco3-bench)
    target_link_libraries(pico-coco3-bench pico_coco3_bench)
    target_compile_definitions(pico-coco3-bench PRIVATE
        PICO_COCO3_IDX_OUTLINE=${PICO_COCO3_IDX_OUTLINE_ON})
endif()
