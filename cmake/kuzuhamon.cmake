# Local input only. A build without the model inside reads the file a release
# carries (src/game/form_file.hpp), and without that one she looks like Agumon.
# DW4_EMBED_KUZUHAMON=OFF leaves a local model out: the programs GitHub builds
# (docs/RELEASE.md) and the local builds that are compared with them.
option(DW4_EMBED_KUZUHAMON "Compile a local Kuzuhamon Maid Mode model into the game" ON)
set(DW4_KUZUHAMON_PACK "" CACHE FILEPATH "Local DW4FORM1 file to compile into the game (tools/forms/README.md)")
set(dw4_form_file "${DW4_KUZUHAMON_PACK}")
if(NOT DW4_EMBED_KUZUHAMON)
  set(dw4_form_file "")
elseif(NOT dw4_form_file)
  file(GLOB dw4_form_file CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/local/kuzuhamon.dw4form")
endif()

add_library(dw4_form_data OBJECT src/game/form_asset.cpp)
set_target_properties(dw4_form_data PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(dw4_form_file)
  if(NOT EXISTS "${dw4_form_file}" OR IS_DIRECTORY "${dw4_form_file}")
    message(FATAL_ERROR "Missing Kuzuhamon build input: ${dw4_form_file}")
  endif()
  set(dw4_form_inc "${CMAKE_CURRENT_BINARY_DIR}/kuzuhamon_data.inc")
  set(dw4_embed_script "${CMAKE_CURRENT_LIST_DIR}/embed_form.cmake")
  add_custom_command(OUTPUT "${dw4_form_inc}"
    COMMAND "${CMAKE_COMMAND}" "-DINPUT=${dw4_form_file}" "-DOUTPUT=${dw4_form_inc}" -P "${dw4_embed_script}"
    DEPENDS "${dw4_form_file}" "${dw4_embed_script}"
    VERBATIM)
  target_sources(dw4_form_data PRIVATE "${dw4_form_inc}")
  target_include_directories(dw4_form_data PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
  target_compile_definitions(dw4_form_data PUBLIC DW4_EMBEDDED_KUZUHAMON=1)
  message(STATUS "Kuzuhamon Maid Mode: embedded")
else()
  message(STATUS "Kuzuhamon Maid Mode: no model inside (the game reads kuzuhamon.dw4form)")
endif()
target_link_libraries(dw4_game PRIVATE dw4_form_data)
