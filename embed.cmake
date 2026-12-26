# The subset font and language catalogs are embedded as byte arrays.
function(embed_asset name path)
  if(NOT IS_ABSOLUTE "${path}")
    set(path "${CMAKE_CURRENT_SOURCE_DIR}/res/${path}")
  endif()
  set(output "${CMAKE_CURRENT_BINARY_DIR}/${name}.c")
  add_custom_command(OUTPUT "${output}"
    COMMAND ${PS2SDK}/bin/bin2c "${path}" "${output}" "${name}"
    DEPENDS "${path}" VERBATIM)
  set(SOURCES ${SOURCES} "${output}" PARENT_SCOPE)
endfunction()

find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(UI_FONT "${CMAKE_CURRENT_BINARY_DIR}/ui_font.ttf")
# Keep the two Latin ranges and every symbol rendered by makeAtlas, including BEL.
add_custom_command(OUTPUT "${UI_FONT}"
  COMMAND "${Python3_EXECUTABLE}" -m fontTools.subset "${CMAKE_CURRENT_SOURCE_DIR}/res/font/font.ttf"
          "--output-file=${UI_FONT}"
          --unicodes=0020-007E,00A0-017F,2190-2193,2195,21BB,25A0,25A1,2600
          --no-ignore-missing-unicodes --layout-features= --drop-tables+=FFTM,GPOS,GSUB,GDEF,MATH
          --name-IDs=0,1,2,3,4,5,6,13,14
  DEPENDS res/font/font.ttf embed.cmake
  COMMENT "Subsetting the embedded UI font" VERBATIM)
embed_asset(ui_font "${UI_FONT}")
foreach(code en de es fr pl pt)
  embed_asset(lang_${code} lang/${code}.lang)
endforeach()
# Decode the art on the build host, independently of the EE toolchain.
find_program(HOST_CXX NAMES c++ g++ clang++ NO_CMAKE_FIND_ROOT_PATH REQUIRED)
set(TEXTURE_TOOL "${CMAKE_CURRENT_BINARY_DIR}/png2texture")
add_custom_command(OUTPUT "${TEXTURE_TOOL}"
  COMMAND "${HOST_CXX}" -std=c++17 "-I${CMAKE_CURRENT_SOURCE_DIR}/src"
          "${CMAKE_CURRENT_SOURCE_DIR}/tools/png2texture.cpp" -lpng -o "${TEXTURE_TOOL}"
  DEPENDS tools/png2texture.cpp src/button.hpp
  COMMENT "Building host PNG converter" VERBATIM)

function(embed_texture name path)
  set(source "${CMAKE_CURRENT_SOURCE_DIR}/res/${path}")
  set(output "${CMAKE_CURRENT_BINARY_DIR}/texture_${name}.cpp")
  add_custom_command(OUTPUT "${output}"
    COMMAND "${TEXTURE_TOOL}" "${source}" "${output}" "${name}" ${ARGN}
    DEPENDS "${source}" "${TEXTURE_TOOL}" embed.cmake
    COMMENT "Converting ${path} to a GS texture" VERBATIM)
  set(SOURCES ${SOURCES} "${output}" PARENT_SCOPE)
endfunction()

foreach(image title loading logo_freehdboot logo_freemcboot logo_hosdmenu
              logo_osdmenu logo_osdmenu_mbr logo_ps2bbl logo_psxbbl)
  embed_texture(${image} ${image}.png)
endforeach()
foreach(button circle cross triangle square start select L1 R1 L2 R2 L3 R3 up down left right)
  embed_texture(${button} buttons/${button}.png --button)
endforeach()
