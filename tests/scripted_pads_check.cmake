# ctest scripted_pads: a player's build (DW4_ONLINE_DEV off) takes no scripted pad into an online game. --online-script
# and --online-ui are refused and not in --help, and an online login beside --input or a menu script ends the start.
# A development build has them all. No run gets as far as a game or a connection: the data folder does not exist.
# -DEXE=<dw4_game> -DDEV=<DW4_ONLINE_DEV> -DWORK=<folder in the build tree>
set(problems "")

function(start expected)
  execute_process(COMMAND "${EXE}" --data "${WORK}/no_such_data" --smoke-test 1 --mute ${ARGN}
    RESULT_VARIABLE code OUTPUT_VARIABLE out ERROR_VARIABLE err TIMEOUT 60)
  string(FIND "${err}" "${expected}" at)
  if(NOT code EQUAL 1 OR at LESS 0)
    set(problems "${problems}\n  ${ARGN}: exit ${code}, not 1 with \"${expected}\": ${err}" PARENT_SCOPE)
  endif()
endfunction()

execute_process(COMMAND "${EXE}" --help RESULT_VARIABLE code OUTPUT_VARIABLE help ERROR_VARIABLE err TIMEOUT 60)
if(NOT code EQUAL 0 OR NOT help MATCHES "--input SCRIPT")
  message(FATAL_ERROR "scripted_pads: --help gave exit ${code}\n${help}\n${err}")
endif()
foreach(option --online-script --online-ui)
  string(FIND "${help}" "  ${option} " at)
  if(DEV AND at LESS 0)
    string(APPEND problems "\n  --help of a development build lacks ${option}")
  elseif(NOT DEV AND NOT at LESS 0)
    string(APPEND problems "\n  --help names ${option}")
  endif()
endforeach()

set(login --online-login nobody --online-play)
if(NOT DEV)
  start("--online-script is for development builds" --online-script script.txt ${login})
  start("--online-ui is for development builds" --online-ui script.txt)
  start("while a script plays the controller (--input)" --input script.txt ${login})
  start("while a script plays the controller (--menu-script)" ${login} --menu-script script.txt)
  start("while a script plays the controller (DW4_MENU_SCRIPT)" ${login} --env DW4_MENU_SCRIPT=script.txt)
endif()
# Offline a script stays welcome: these runs get as far as the missing game data.
start("no_such_data" --input script.txt)
start("no_such_data" --menu-script script.txt)
if(DEV)
  start("no_such_data" --online-script script.txt --online-ui script.txt --input script.txt ${login})
endif()

if(problems)
  message(FATAL_ERROR "scripted_pads:${problems}")
endif()
message("scripted_pads: as a ${EXE} should")
