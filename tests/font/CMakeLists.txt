cmake_minimum_required(VERSION 3.18)
project(font_check LANGUAGES C CXX)

# Compare the same FreeType release with its standard and PS2 module lists.
include(../../cmake/freetype.cmake)
add_subdirectory("${freetype_SOURCE_DIR}" full EXCLUDE_FROM_ALL)
foreach(lib freetype r3_freetype)
    add_executable(check_${lib} render.cpp)
    target_compile_features(check_${lib} PRIVATE cxx_std_17)
    target_include_directories(check_${lib} PRIVATE ../../src)
    target_link_libraries(check_${lib} PRIVATE ${lib})
endforeach()

add_custom_target(check ALL
    COMMAND check_freetype "${CMAKE_CURRENT_SOURCE_DIR}/../../res/font/font.ttf" original.bin
    COMMAND check_r3_freetype "${CMAKE_CURRENT_SOURCE_DIR}/../../res/font/font.ttf" external.bin
    COMMAND check_r3_freetype "${UI_FONT}" embedded.bin
    COMMAND ${CMAKE_COMMAND} -E compare_files original.bin external.bin
    COMMAND ${CMAKE_COMMAND} -E compare_files original.bin embedded.bin
    COMMENT "Comparing layout metrics and grayscale pixels for every UI glyph"
    VERBATIM)
