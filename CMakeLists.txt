cmake_minimum_required(VERSION 3.18)

include($ENV{PS2SDK}/ps2dev.cmake)

project(r3configurator)
include(cmake/freetype.cmake)

# Executable names
set(EE_BIN "r3configurator_unc.elf")
set(EE_BIN_PKD "r3configurator.elf")

# Output directory
set(OUTDIR "release" CACHE STRING "Release directory")

# Options
option(ENABLE_DEBUG "Build the app at -O2 without LTO and keep C++ name demangling" OFF)
option(POWERPC_UART "Enable PowerPC UART" OFF)

set(SOURCES
    src/main.cpp src/config.cpp src/schema.cpp src/document.cpp src/network.cpp
    src/ui.cpp src/editor.cpp src/keyboard.cpp src/display.cpp
    src/entries.cpp src/actions.cpp src/arguments.cpp src/paths.cpp
    src/devices/init.cpp src/devices/pad.cpp src/devices/mc.cpp
    src/devices/storage.cpp src/devices/utils.cpp
)
include(irx.cmake)
include(embed.cmake)

# Git version for splash (git describe --always --dirty --tags --exclude nightly)
find_package(Git QUIET)
if(GIT_FOUND)
  execute_process(
        COMMAND ${GIT_EXECUTABLE} describe --always --dirty --tags --exclude nightly
        OUTPUT_VARIABLE GIT_VERSION
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    )
endif()

if(NOT GIT_VERSION)
  set(GIT_VERSION "unknown")
endif()

# App version shown in UI/splash:
# - defaults to git describe
# - can be overridden by CI/release jobs (e.g. 1.2.0)
set(APP_VERSION_OVERRIDE "" CACHE STRING "Optional override for displayed app version (e.g. 1.2.0)")
if(APP_VERSION_OVERRIDE STREQUAL "")
  set(APP_VERSION_VALUE "${GIT_VERSION}")
else()
  set(APP_VERSION_VALUE "${APP_VERSION_OVERRIDE}")
endif()
if(APP_VERSION_VALUE STREQUAL "")
  set(APP_VERSION_VALUE "unknown")
endif()

add_definitions(-DAPP_VERSION=\"${APP_VERSION_VALUE}\")

if(POWERPC_UART)
  add_definitions(-DPOWERPC_UART)
endif()

# Main executable
add_executable(${EE_BIN} ${SOURCES})
target_compile_features(${EE_BIN} PRIVATE cxx_std_17)
target_compile_options(${EE_BIN} PRIVATE -Wall -ffunction-sections -fdata-sections
    $<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions;-fno-rtti>)
target_link_options(${EE_BIN} PRIVATE -Wl,--gc-sections)
if(ENABLE_DEBUG OR CMAKE_BUILD_TYPE STREQUAL "Debug")
    # Keep our objects out of LTO. The linker still needs its default
    # plugin to read the prebuilt gsKit and dmaKit archives.
    set(EE_OPTIMIZATIONS -O2)
    target_compile_definitions(${EE_BIN} PRIVATE DEBUG)
    target_compile_options(${EE_BIN} PRIVATE -fno-lto)
else()
    set(EE_OPTIMIZATIONS -Os -flto)
    # libstdc++'s verbose terminate handler references the full name demangler.
    target_sources(${EE_BIN} PRIVATE src/compact_diagnostics.cpp)
    target_link_options(${EE_BIN} PRIVATE -Wl,--wrap=__cxa_demangle)
endif()
# Use the same optimization level when GCC compiles and links the EE code.
target_compile_options(${EE_BIN} PRIVATE ${EE_OPTIMIZATIONS})
target_link_options(${EE_BIN} PRIVATE ${EE_OPTIMIZATIONS})

target_include_directories(${EE_BIN}
    PRIVATE
    src src/include
    $ENV{PS2DEV}/gsKit/include
)

target_link_directories(${EE_BIN}
    PRIVATE
    $ENV{PS2DEV}/gsKit/lib
)

target_link_libraries(${EE_BIN}
    patches
    fileXio
    pad
    rm
    cdvd
    poweroff
    libdebug.a
    r3_freetype
    gskit
    dmakit
    mc
)

# Share the release version between title.cfg and the BootManager script.
set(SAS_TITLE_VERSION "" CACHE STRING "Optional version override for title.cfg and APPINFO.PBT")
if(SAS_TITLE_VERSION STREQUAL "")
  # Match Actions for local git describe versions. BootManager adds its own v.
  string(REGEX REPLACE "^v([0-9])" "\\1" SAS_TITLE_VERSION_VALUE "${APP_VERSION_VALUE}")
else()
  set(SAS_TITLE_VERSION_VALUE "${SAS_TITLE_VERSION}")
endif()

if(SAS_TITLE_VERSION_VALUE STREQUAL "")
  set(SAS_TITLE_VERSION_VALUE "unknown")
endif()

set(SAS_TITLE_SOURCE "${CMAKE_SOURCE_DIR}/SAS/title.cfg")
set(SAS_TITLE_GENERATED "${CMAKE_CURRENT_BINARY_DIR}/generated/SAS/title.cfg")
set(SAS_TITLE_GEN_SCRIPT "${CMAKE_SOURCE_DIR}/cmake/generate_title_cfg.cmake")
set(SAS_APPINFO_GENERATED "${CMAKE_CURRENT_BINARY_DIR}/generated/SAS/APPINFO.PBT")
configure_file(SAS/APPINFO.PBT.in "${SAS_APPINFO_GENERATED}" @ONLY NEWLINE_STYLE CRLF)
add_custom_command(
    TARGET ${EE_BIN} POST_BUILD
    COMMAND ${PS2DEV}/bin/ps2-packer $<TARGET_FILE:${EE_BIN}> ${CMAKE_CURRENT_BINARY_DIR}/${EE_BIN_PKD}
    COMMENT "Packing ${EE_BIN} as ${EE_BIN_PKD}"
    VERBATIM
)

# Refresh documentation and metadata even when the ELF is already up to date.
add_custom_target(package_native ALL
    DEPENDS ${EE_BIN}
    COMMAND ${CMAKE_COMMAND} -E make_directory "${OUTDIR}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different res/font/LICENSE "${OUTDIR}/FONT-LICENSE"
    COMMAND ${CMAKE_COMMAND} "-DINPUT=${SAS_TITLE_SOURCE}"
                             "-DOUTPUT=${SAS_TITLE_GENERATED}"
                             "-DTITLE_VERSION=${SAS_TITLE_VERSION_VALUE}"
                             -P "${SAS_TITLE_GEN_SCRIPT}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different README.md r3configurator.cnf
            "${CMAKE_CURRENT_BINARY_DIR}/${EE_BIN_PKD}" "${SAS_TITLE_GENERATED}" "${SAS_APPINFO_GENERATED}"
            SAS/icon.sys SAS/copy.icn SAS/del.icn SAS/list.icn "${OUTDIR}/"
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    COMMENT "Copying native ELF and SAS assets to ${OUTDIR}"
    VERBATIM
)
