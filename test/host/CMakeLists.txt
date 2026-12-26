# Host tests (CoCo §15). Every one of these builds src/core/ with the
# system compiler and no Pico SDK. One binary per area; exit 77 is a skip,
# and a skip is not a pass.

set(PICO_COCO3_HOST_TESTS
    test_skeleton
    test_mc6809_behaviour
    test_hd6309_behaviour
    test_bench
    test_mc6821
    test_gime
    test_machine
    test_irq
    test_video
    test_raster
    test_gime_measured
    test_keymap
    test_panel
    test_composite
    test_audio
    test_pwmshape
    test_settings
    test_dirlist
    test_dskimg
    test_sdf
    test_snapshot
    test_mpi
    test_smartwatch
    test_acia
    test_orchnet
    test_sym12
)

foreach(t ${PICO_COCO3_HOST_TESTS})
    add_executable(${t} ${t}.c)
    target_link_libraries(${t} PRIVATE pico_coco3_core)
    target_include_directories(${t} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(${t} PRIVATE m)
    target_compile_options(${t} PRIVATE ${PICO_COCO3_WARNINGS})
    add_test(NAME ${t} COMMAND ${t})
    set_tests_properties(${t} PROPERTIES SKIP_RETURN_CODE 77)
endforeach()

# The tests on the owner's ROM, found by test/host/guest3.c.
add_executable(test_boot test_boot.c guest3.c)
target_link_libraries(test_boot PRIVATE pico_coco3_core)
target_include_directories(test_boot PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(test_boot PRIVATE ${PICO_COCO3_WARNINGS})
target_compile_definitions(test_boot PRIVATE PICO_COCO3_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
add_test(NAME test_boot COMMAND test_boot)
set_tests_properties(test_boot PROPERTIES SKIP_RETURN_CODE 77)

# The RS-DOS controller (design.md §6 M7): the chip's parts run
# everywhere, Disk BASIC's where guest3.c finds both ROMs.
add_executable(test_disk test_disk.c guest3.c)
target_link_libraries(test_disk PRIVATE pico_coco3_core)
target_include_directories(test_disk PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(test_disk PRIVATE ${PICO_COCO3_WARNINGS})
target_compile_definitions(test_disk PRIVATE PICO_COCO3_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
add_test(NAME test_disk COMMAND test_disk)
set_tests_properties(test_disk PROPERTIES SKIP_RETURN_CODE 77)

# ROM cartridges and the Multi-Pak on the real ROMs (design.md §6 M13).
add_executable(test_cart test_cart.c guest3.c)
target_link_libraries(test_cart PRIVATE pico_coco3_core)
target_include_directories(test_cart PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(test_cart PRIVATE ${PICO_COCO3_WARNINGS})
target_compile_definitions(test_cart PRIVATE PICO_COCO3_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
add_test(NAME test_cart COMMAND test_cart)
set_tests_properties(test_cart PROPERTIES SKIP_RETURN_CODE 77)

# Save states over the real ROMs (design.md §6 M12): BASIC, and Disk
# BASIC with a disk, where guest3.c finds them.
add_executable(test_snapshot_rom test_snapshot_rom.c guest3.c)
target_link_libraries(test_snapshot_rom PRIVATE pico_coco3_core)
target_include_directories(test_snapshot_rom PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(test_snapshot_rom PRIVATE ${PICO_COCO3_WARNINGS})
target_compile_definitions(test_snapshot_rom PRIVATE PICO_COCO3_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
add_test(NAME test_snapshot_rom COMMAND test_snapshot_rom)
set_tests_properties(test_snapshot_rom PROPERTIES SKIP_RETURN_CODE 77)

add_executable(test_pkb2 test_pkb2.c ${PROJECT_SOURCE_DIR}/src/port/kbd.c)
target_link_libraries(test_pkb2 PRIVATE pico_coco3_core)
target_include_directories(test_pkb2 PRIVATE sdk_sim ${PROJECT_SOURCE_DIR}/src/port)
target_compile_options(test_pkb2 PRIVATE ${PICO_COCO3_WARNINGS})
add_test(NAME test_pkb2 COMMAND test_pkb2)

# The CoCo SDC (design.md §6 M16): the port's own disk, cartridge and SDC
# files over a card and a PSRAM of the host's (card_sim/).
add_library(card_sim STATIC
    card_sim/card_sim.c
    ${PROJECT_SOURCE_DIR}/src/port/carts.c
    ${PROJECT_SOURCE_DIR}/src/port/dskio.c
    ${PROJECT_SOURCE_DIR}/src/port/sdcio.c)
target_link_libraries(card_sim PUBLIC pico_coco3_core)
target_include_directories(card_sim PUBLIC card_sim ${PROJECT_SOURCE_DIR}/src/port)
target_compile_definitions(card_sim PRIVATE "BOARD_PSRAM_NOCACHE=(uintptr_t)sim_psram")
target_compile_options(card_sim PRIVATE ${PICO_COCO3_WARNINGS})
add_executable(test_sdc test_sdc.c)
target_link_libraries(test_sdc PRIVATE card_sim)
target_compile_options(test_sdc PRIVATE ${PICO_COCO3_WARNINGS})
add_test(NAME test_sdc COMMAND test_sdc)
# Screenshots (design.md §6), by the port's own file on the same card.
add_executable(test_shot test_shot.c ${PROJECT_SOURCE_DIR}/src/port/shotio.c)
target_link_libraries(test_shot PRIVATE card_sim)
target_include_directories(test_shot PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(test_shot PRIVATE ${PICO_COCO3_WARNINGS})
add_test(NAME test_shot COMMAND test_shot)
# The Games Master Cartridge (design.md §6 M22), its ROMs off the same card.
add_executable(test_gmc test_gmc.c)
target_link_libraries(test_gmc PRIVATE card_sim)
target_include_directories(test_gmc PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(test_gmc PRIVATE ${PICO_COCO3_WARNINGS})
add_test(NAME test_gmc COMMAND test_gmc)
# And the test pak of our own, by ear.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(PICO_COCO3_TEST_PAK ${CMAKE_CURRENT_BINARY_DIR}/M22TEST.ROM)
add_custom_command(OUTPUT ${PICO_COCO3_TEST_PAK}
    COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/make-test-gmc.py ${PICO_COCO3_TEST_PAK}
    DEPENDS ${PROJECT_SOURCE_DIR}/tools/make-test-gmc.py)
add_executable(test_gmc_pak test_gmc_pak.c ${PICO_COCO3_TEST_PAK})
target_link_libraries(test_gmc_pak PRIVATE pico_coco3_core)
target_compile_options(test_gmc_pak PRIVATE ${PICO_COCO3_WARNINGS})
add_test(NAME test_gmc_pak COMMAND test_gmc_pak ${PICO_COCO3_TEST_PAK})
add_executable(test_sdc_rom test_sdc_rom.c guest3.c)
target_link_libraries(test_sdc_rom PRIVATE card_sim)
target_include_directories(test_sdc_rom PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(test_sdc_rom PRIVATE ${PICO_COCO3_WARNINGS})
target_compile_definitions(test_sdc_rom PRIVATE PICO_COCO3_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
add_test(NAME test_sdc_rom COMMAND test_sdc_rom)
set_tests_properties(test_sdc_rom PROPERTIES SKIP_RETURN_CODE 77)

# SHA-1 and the digest the board looks for (design.md §6 M5): runs
# everywhere, and checks the owner's image too where guest3.c finds it.
add_executable(test_sha1 test_sha1.c guest3.c)
target_link_libraries(test_sha1 PRIVATE pico_coco3_core)
target_include_directories(test_sha1 PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(test_sha1 PRIVATE ${PICO_COCO3_WARNINGS})
target_compile_definitions(test_sha1 PRIVATE PICO_COCO3_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
add_test(NAME test_sha1 COMMAND test_sha1)

# The bench's library brings the slow path, which the CPU tests define
# for themselves, so only test_bench links it.
target_link_libraries(test_bench PRIVATE pico_coco3_bench)

# The CPU oracle (CoCo §7.4, §15.2): our core against XRoar's mc6809.c,
# from the pinned checkout tools/trace/build-xroar.sh makes. XRoar's files
# are compiled here as a tool and linked only into this test (D2, D8);
# none is in the tree. Without the checkout the test is built as a skip,
# so CTest says so rather than leaving it out.
set(PICO_COCO3_XROAR_DIR ${PROJECT_SOURCE_DIR}/reference/xroar
    CACHE PATH "XRoar checkout at the pinned release (tools/trace/build-xroar.sh)")

if (EXISTS ${PICO_COCO3_XROAR_DIR}/src/mc6809/mc6809.c)
    # XRoar's own warnings are not ours to fix: no -Werror on its files.
    add_library(xroar_mc6809 STATIC
        ${PICO_COCO3_XROAR_DIR}/src/mc6809/mc6809.c
        ${PICO_COCO3_XROAR_DIR}/portalib/delegate.c
        xroar_cpu.c
    )
    target_include_directories(xroar_mc6809 PRIVATE
        ${PICO_COCO3_XROAR_DIR}
        ${PICO_COCO3_XROAR_DIR}/src
        ${PICO_COCO3_XROAR_DIR}/portalib
        ${CMAKE_CURRENT_SOURCE_DIR})
    set_target_properties(xroar_mc6809 PROPERTIES C_EXTENSIONS ON)

    # The HD6309 (design.md §6): XRoar's hd6309.c beside its mc6809.c,
    # whose MC6809 functions it calls, and the driver built for it.
    add_library(xroar_hd6309 STATIC
        ${PICO_COCO3_XROAR_DIR}/src/mc6809/mc6809.c
        ${PICO_COCO3_XROAR_DIR}/src/mc6809/hd6309.c
        ${PICO_COCO3_XROAR_DIR}/portalib/delegate.c
        xroar_cpu.c
    )
    target_include_directories(xroar_hd6309 PRIVATE
        ${PICO_COCO3_XROAR_DIR}
        ${PICO_COCO3_XROAR_DIR}/src
        ${PICO_COCO3_XROAR_DIR}/portalib
        ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(xroar_hd6309 PRIVATE XR_HD6309=1)
    set_target_properties(xroar_hd6309 PROPERTIES C_EXTENSIONS ON)

    # A tool, not a test: the 6309's cycle counts as the core's tables.
    add_executable(xroar_hd6309_cycles xroar_hd6309_cycles.c)
    target_link_libraries(xroar_hd6309_cycles PRIVATE xroar_hd6309)
    target_include_directories(xroar_hd6309_cycles PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_options(xroar_hd6309_cycles PRIVATE ${PICO_COCO3_WARNINGS})

    add_executable(test_mc6809_oracle test_mc6809_oracle.c)
    target_link_libraries(test_mc6809_oracle PRIVATE pico_coco3_core xroar_mc6809)
    target_include_directories(test_mc6809_oracle PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_options(test_mc6809_oracle PRIVATE ${PICO_COCO3_WARNINGS})
    # A Release build of the oracle runs in about a tenth of the time.
    target_compile_options(test_mc6809_oracle PRIVATE -O2)

    # The same test against the HD6309 (design.md §6).
    add_executable(test_hd6309_oracle test_mc6809_oracle.c)
    target_compile_definitions(test_hd6309_oracle PRIVATE ORACLE_HD6309=1)
    target_link_libraries(test_hd6309_oracle PRIVATE pico_coco3_core xroar_hd6309)
    target_include_directories(test_hd6309_oracle PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_options(test_hd6309_oracle PRIVATE ${PICO_COCO3_WARNINGS} -O2)

    # The Games Master Cartridge's SN76489 (design.md §6 M22). XRoar's
    # filter.c is only what its chip needs to run.
    add_executable(test_sn76489_oracle test_sn76489_oracle.c ${PROJECT_SOURCE_DIR}/src/core/sn76489.c)
    add_library(xroar_psg STATIC
        ${PICO_COCO3_XROAR_DIR}/src/sn76489.c
        ${PICO_COCO3_XROAR_DIR}/src/filter.c
        xroar_psg.c
    )
    target_include_directories(xroar_psg PRIVATE
        ${PICO_COCO3_XROAR_DIR}
        ${PICO_COCO3_XROAR_DIR}/src
        ${PICO_COCO3_XROAR_DIR}/portalib
        ${CMAKE_CURRENT_SOURCE_DIR})
    set_target_properties(xroar_psg PROPERTIES C_EXTENSIONS ON)
    # Both chips have an sn76489_write.
    target_compile_definitions(xroar_psg PRIVATE sn76489_write=xr_sn76489_write)
    target_link_libraries(test_sn76489_oracle PRIVATE xroar_psg m)
    target_include_directories(test_sn76489_oracle PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}
        ${PROJECT_SOURCE_DIR}/src/core)
    target_compile_options(test_sn76489_oracle PRIVATE ${PICO_COCO3_WARNINGS} -O2)

    # The picture oracle (design.md §6 M4): XRoar's GIME, run alone.
    add_library(xroar_gime STATIC
        ${PICO_COCO3_XROAR_DIR}/src/tcc1014/tcc1014.c
        ${PICO_COCO3_XROAR_DIR}/src/tcc1014/font-gime.c
        ${PICO_COCO3_XROAR_DIR}/src/events.c
        ${PICO_COCO3_XROAR_DIR}/portalib/delegate.c
        xroar_gime.c
    )
    target_include_directories(xroar_gime PRIVATE
        ${PICO_COCO3_XROAR_DIR}
        ${PICO_COCO3_XROAR_DIR}/src
        ${PICO_COCO3_XROAR_DIR}/portalib
        ${CMAKE_CURRENT_SOURCE_DIR})
    set_target_properties(xroar_gime PROPERTIES C_EXTENSIONS ON)

    add_executable(test_video_oracle test_video_oracle.c)
    target_link_libraries(test_video_oracle PRIVATE pico_coco3_core xroar_gime)
    target_include_directories(test_video_oracle PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_options(test_video_oracle PRIVATE ${PICO_COCO3_WARNINGS} -O2)

    # The composite monitor's (design.md §6 M18): the same GIME, through
    # XRoar's composite renderer.
    add_library(xroar_render STATIC
        ${PICO_COCO3_XROAR_DIR}/src/vo_render.c
        ${PICO_COCO3_XROAR_DIR}/src/ntsc.c
        ${PICO_COCO3_XROAR_DIR}/src/filter.c
        ${PICO_COCO3_XROAR_DIR}/src/colourspace.c
        ${PICO_COCO3_XROAR_DIR}/src/messenger.c
        ${PICO_COCO3_XROAR_DIR}/src/ui.c
        ${PICO_COCO3_XROAR_DIR}/portalib/xmalloc.c
        ${PICO_COCO3_XROAR_DIR}/portalib/intfuncs.c
        ${PICO_COCO3_XROAR_DIR}/portalib/slist.c
        xroar_render.c
    )
    target_include_directories(xroar_render PRIVATE
        ${PICO_COCO3_XROAR_DIR}
        ${PICO_COCO3_XROAR_DIR}/src
        ${PICO_COCO3_XROAR_DIR}/portalib
        ${CMAKE_CURRENT_SOURCE_DIR})
    set_target_properties(xroar_render PROPERTIES C_EXTENSIONS ON)
    # xroar_gime.c has a stand-in for xmalloc, which this has whole.
    target_compile_definitions(xroar_render PRIVATE xmalloc=xr_xmalloc)

    add_executable(test_composite_oracle test_composite_oracle.c)
    target_link_libraries(test_composite_oracle PRIVATE pico_coco3_core xroar_gime xroar_render m)
    target_include_directories(test_composite_oracle PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_options(test_composite_oracle PRIVATE ${PICO_COCO3_WARNINGS} -O2)
else()
    message(STATUS "pico-coco3: no XRoar at ${PICO_COCO3_XROAR_DIR}; the oracles will skip "
                   "(tools/trace/build-xroar.sh --checkout-only)")
    foreach(t test_mc6809_oracle test_hd6309_oracle test_video_oracle test_composite_oracle
              test_sn76489_oracle)
        add_executable(${t} test_skip.c)
        target_include_directories(${t} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
        target_compile_definitions(${t} PRIVATE
            SKIP_REASON="no XRoar checkout at ${PICO_COCO3_XROAR_DIR}: run tools/trace/build-xroar.sh --checkout-only")
    endforeach()
endif()
foreach(t test_mc6809_oracle test_hd6309_oracle test_video_oracle test_composite_oracle
          test_sn76489_oracle)
    add_test(NAME ${t} COMMAND ${t})
    set_tests_properties(${t} PROPERTIES SKIP_RETURN_CODE 77 LABELS oracle)
endforeach()

# BASIC's own sounds against the model (design.md §6 M8), on the owner's ROM.
add_executable(test_audio_rom test_audio_rom.c guest3.c)
target_link_libraries(test_audio_rom PRIVATE pico_coco3_core m)
target_include_directories(test_audio_rom PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(test_audio_rom PRIVATE ${PICO_COCO3_WARNINGS})
target_compile_definitions(test_audio_rom PRIVATE PICO_COCO3_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
add_test(NAME test_audio_rom COMMAND test_audio_rom)
set_tests_properties(test_audio_rom PROPERTIES SKIP_RETURN_CODE 77)

# The drives' sounds (design.md §6 M8): the voice and the machine run
# everywhere, Disk BASIC's DIR where guest3.c finds both ROMs.
add_executable(test_drivesnd test_drivesnd.c guest3.c)
target_link_libraries(test_drivesnd PRIVATE pico_coco3_core m)
target_include_directories(test_drivesnd PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(test_drivesnd PRIVATE ${PICO_COCO3_WARNINGS})
target_compile_definitions(test_drivesnd PRIVATE PICO_COCO3_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
add_test(NAME test_drivesnd COMMAND test_drivesnd)
set_tests_properties(test_drivesnd PROPERTIES SKIP_RETURN_CODE 77)

# The port's audio path, heard (design.md §6 M8): src/port/audio.c itself,
# built against sdk_sim/'s stand-ins for the SDK, whose DMA reads the ring
# as the hardware does and hands every word to a sink.
add_executable(test_audio_port test_audio_port.c ${PROJECT_SOURCE_DIR}/src/port/audio.c
    sdk_sim/sdk_sim.c)
target_link_libraries(test_audio_port PRIVATE pico_coco3_core m)
target_include_directories(test_audio_port BEFORE PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/sdk_sim
    ${CMAKE_CURRENT_SOURCE_DIR} ${PROJECT_SOURCE_DIR}/src/port)
target_compile_options(test_audio_port PRIVATE ${PICO_COCO3_WARNINGS})
add_test(NAME test_audio_port COMMAND test_audio_port)

# NitrOS-9 Level 2 from disk (design.md §6 M9), where guest3.c finds both
# ROMs and the disks are in roms/.
add_executable(test_os9 test_os9.c guest3.c)
target_link_libraries(test_os9 PRIVATE pico_coco3_core)
target_include_directories(test_os9 PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(test_os9 PRIVATE ${PICO_COCO3_WARNINGS})
target_compile_definitions(test_os9 PRIVATE PICO_COCO3_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
add_test(NAME test_os9 COMMAND test_os9)
set_tests_properties(test_os9 PROPERTIES SKIP_RETURN_CODE 77)

# GIMESCOR against its results from real CoCo 3s (design.md §7), where the
# ROMs and its disk are in roms/: each GIME, and the control.
add_executable(test_gimescor test_gimescor.c guest3.c)
target_link_libraries(test_gimescor PRIVATE pico_coco3_core)
target_include_directories(test_gimescor PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(test_gimescor PRIVATE ${PICO_COCO3_WARNINGS})
target_compile_definitions(test_gimescor PRIVATE PICO_COCO3_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
foreach(g 1987 1986 xroar)
    add_test(NAME test_gimescor_${g} COMMAND test_gimescor ${g})
    set_tests_properties(test_gimescor_${g} PROPERTIES SKIP_RETURN_CODE 77)
endforeach()

# The GIME against Luc Dion's reports from real CoCo 3s of both parts
# (design.md §6 M23), read from the pinned checkout
# tools/gime/fetch-gime-twins.sh makes, and never copied into the tree.
set(PICO_COCO3_GIME_TWINS_DIR ${PROJECT_SOURCE_DIR}/reference/gime-twins
    CACHE PATH "GIME Twins at the pinned commit (tools/gime/fetch-gime-twins.sh)")
if (EXISTS ${PICO_COCO3_GIME_TWINS_DIR}/tests/cases/timer_V0.5.txt)
    add_executable(test_gime_twins test_gime_twins.c)
    target_link_libraries(test_gime_twins PRIVATE pico_coco3_core m)
    target_compile_definitions(test_gime_twins PRIVATE
        PICO_COCO3_GIME_TWINS_DIR="${PICO_COCO3_GIME_TWINS_DIR}")
else()
    message(STATUS "pico-coco3: no GIME Twins at ${PICO_COCO3_GIME_TWINS_DIR}; its oracle will skip "
                   "(tools/gime/fetch-gime-twins.sh)")
    add_executable(test_gime_twins test_skip.c)
    target_compile_definitions(test_gime_twins PRIVATE
        SKIP_REASON="no GIME Twins at ${PICO_COCO3_GIME_TWINS_DIR}: run tools/gime/fetch-gime-twins.sh")
endif()
target_include_directories(test_gime_twins PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(test_gime_twins PRIVATE ${PICO_COCO3_WARNINGS})
foreach(t timer frame borders midframe latch blink others control)
    add_test(NAME test_gime_twins_oracle_${t} COMMAND test_gime_twins ${t})
    set_tests_properties(test_gime_twins_oracle_${t} PROPERTIES SKIP_RETURN_CODE 77 LABELS oracle)
endforeach()

# The Speech/Sound Cartridge's chips (design.md §6 M14), pico-coco's
# tests: the TMS7040 and the SP0256, their oracles where the ROMs are in
# roms/ and MAME's trace and files are fetched (tools/mame/).
foreach(t test_tms7000 test_sp0256 test_rs232 test_ssc)
    add_executable(${t} ${t}.c guest3.c)
    target_link_libraries(${t} PRIVATE pico_coco3_core m)
    target_include_directories(${t} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_options(${t} PRIVATE ${PICO_COCO3_WARNINGS})
    target_compile_definitions(${t} PRIVATE PICO_COCO3_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    add_test(NAME ${t} COMMAND ${t})
    set_tests_properties(${t} PROPERTIES SKIP_RETURN_CODE 77)
endforeach()

# The AY's tests (test_ay8912) give the chip a sink of their own, so
# they build its file and the pcm without the core library, whose ssc.c
# defines the cartridge's sink (ay8912.h).
add_executable(test_ay8912 test_ay8912.c ${PROJECT_SOURCE_DIR}/src/core/ay8912.c
               ${PROJECT_SOURCE_DIR}/src/core/pcm.c ${PROJECT_SOURCE_DIR}/src/core/drivesnd.c)
target_include_directories(test_ay8912 PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${PROJECT_SOURCE_DIR}/src/core)
target_link_libraries(test_ay8912 PRIVATE m)
target_compile_options(test_ay8912 PRIVATE ${PICO_COCO3_WARNINGS})
add_test(NAME test_ay8912 COMMAND test_ay8912)
set_tests_properties(test_ay8912 PROPERTIES SKIP_RETURN_CODE 77)

# The SP0256's oracle (CoCo §12.9): MAME's sp0256.cpp, fetched at a
# pinned commit into reference/mame (tools/mame/fetch-mame.sh), compiled
# through a shim of the little of MAME's framework it needs, linked only
# into test_sp0256 (D2, D8). Without it, test_sp0256 runs its own tests
# and says the oracle was skipped.
set(PICO_COCO3_MAME_DIR ${PROJECT_SOURCE_DIR}/reference/mame
    CACHE PATH "MAME's files at the pinned commit (tools/mame/fetch-mame.sh)")
if (EXISTS ${PICO_COCO3_MAME_DIR}/sp0256.cpp)
    enable_language(CXX)
    add_library(mame_sp0256 STATIC ${PICO_COCO3_MAME_DIR}/sp0256.cpp mame_sp0256.cpp)
    target_include_directories(mame_sp0256 PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/mame_shim
        ${PICO_COCO3_MAME_DIR} ${CMAKE_CURRENT_SOURCE_DIR})
    set_target_properties(mame_sp0256 PROPERTIES CXX_STANDARD 17)
    target_compile_options(mame_sp0256 PRIVATE -w)
    target_link_libraries(test_sp0256 PRIVATE mame_sp0256)
    target_compile_definitions(test_sp0256 PRIVATE PICO_COCO3_MAME_SP0256=1)
    set_target_properties(test_sp0256 PROPERTIES LINKER_LANGUAGE CXX)
    set_tests_properties(test_sp0256 PROPERTIES LABELS oracle)
else()
    message(STATUS "pico-coco3: no MAME sp0256.cpp at ${PICO_COCO3_MAME_DIR}; test_sp0256 runs "
                   "without its oracle (tools/mame/fetch-mame.sh)")
endif()
