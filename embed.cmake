# Each resource is a byte array linked into the EE executable.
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
foreach(image title loading logo_freehdboot logo_freemcboot logo_hosdmenu
              logo_osdmenu logo_osdmenu_mbr logo_ps2bbl logo_psxbbl)
  embed_asset(${image}_png ${image}.png)
endforeach()
foreach(button circle cross triangle square start select L1 R1 L2 R2 L3 R3 up down left right)
  embed_asset(${button}_png buttons/${button}.png)
endforeach()
