include(FetchContent)
if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()

# Fetch sources only. The upstream build registers every font driver.
FetchContent_Declare(freetype
    URL https://download.savannah.gnu.org/releases/freetype/freetype-2.14.1.tar.xz
    URL_HASH SHA256=32427e8c471ac095853212a37aef816c60b42052d4d9e48230bab3bdf2936ccc
    SOURCE_SUBDIR src/base
)
FetchContent_MakeAvailable(freetype)
set(ft_src "${freetype_SOURCE_DIR}/src")
add_library(r3_freetype STATIC
    ${ft_src}/base/ftbase.c
    ${ft_src}/base/ftsystem.c
    ${ft_src}/base/ftinit.c
    ${ft_src}/base/ftdebug.c
    ${ft_src}/base/ftbitmap.c
    ${ft_src}/sfnt/sfnt.c
    ${ft_src}/truetype/truetype.c
    ${ft_src}/smooth/smooth.c
)
target_include_directories(r3_freetype PUBLIC
    "${freetype_SOURCE_DIR}/include" "${CMAKE_CURRENT_LIST_DIR}/freetype")
target_compile_definitions(r3_freetype
    PRIVATE FT2_BUILD_LIBRARY FT_CONFIG_MODULES_H="r3modules.h"
    PUBLIC FT_CONFIG_OPTIONS_H="r3options.h")
target_compile_options(r3_freetype PRIVATE -Os -ffunction-sections -fdata-sections)
