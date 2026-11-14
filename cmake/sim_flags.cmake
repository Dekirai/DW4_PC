# Determinism across platforms (docs/ANDROID.md, "Determinism across
# platforms"; include/dw4/sim_math.hpp): the simulation's targets compute the
# same bits on every compiler. Included by the root CMakeLists.txt after the
# portable libraries exist.
#
# - Clang and GCC: no contraction of a * b + c into fused multiply-adds
#   (Clang contracts by default since version 14 wherever the target has
#   FMA: every AArch64 CPU), no fast math, char signed as on x86 (AArch64
#   makes plain char unsigned).
# - MSVC: /fp:precise (the default; it does not contract on x64) and never
#   /fp:fast or /fp:contract; the hand-made Gekko and MSL routines keep their
#   /fp:strict.
# The check at the end of the configure stops it with an error when a
# simulation target misses its flags (a later edit, a toolchain file, a
# preset). The start-up self-test (src/engine/sim_selftest.cpp) proves the
# result at run time.
set(DW4_SIM_TARGETS dw4_core dw4_engine dw4_online)
set(DW4_SIM_FLAGS_GNU -ffp-contract=off -fno-fast-math -fsigned-char)
if(NOT MSVC)
  foreach(target ${DW4_SIM_TARGETS})
    target_compile_options(${target} PRIVATE ${DW4_SIM_FLAGS_GNU})
  endforeach()
endif()

function(dw4_check_simulation_fp_flags)
  set(targets ${DW4_SIM_TARGETS})
  if(TARGET dw4_game)
    list(APPEND targets dw4_game) # (the input scripts, the bots, the smoke loop)
  endif()
  set(problems "")
  foreach(target ${targets})
    get_target_property(options ${target} COMPILE_OPTIONS)
    if(NOT options)
      set(options "")
    endif()
    if(MSVC)
      foreach(flag ${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_RELEASE} ${CMAKE_CXX_FLAGS_RELWITHDEBINFO} ${CMAKE_CXX_FLAGS_DEBUG} ${options})
        if(flag MATCHES "^[/-]fp:(fast|contract)$")
          list(APPEND problems "${target}: ${flag}")
        endif()
      endforeach()
    else()
      foreach(flag ${DW4_SIM_FLAGS_GNU})
        if(NOT flag IN_LIST options)
          list(APPEND problems "${target}: ${flag} missing")
        endif()
      endforeach()
      string(REGEX MATCH "-ffast-math|-Ofast|-ffp-contract=(fast|on)|-funsigned-char" bad "${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_RELEASE} ${CMAKE_CXX_FLAGS_RELWITHDEBINFO} ${CMAKE_CXX_FLAGS_DEBUG}")
      if(bad)
        list(APPEND problems "CMAKE_CXX_FLAGS*: ${bad}")
      endif()
    endif()
  endforeach()
  if(problems)
    list(REMOVE_DUPLICATES problems)
    string(REPLACE ";" "\n  " text "${problems}")
    message(FATAL_ERROR "The simulation's floating-point flags (cmake/sim_flags.cmake, docs/ANDROID.md \"Determinism across platforms\"):\n  ${text}")
  endif()
endfunction()
cmake_language(DEFER DIRECTORY ${CMAKE_SOURCE_DIR} CALL dw4_check_simulation_fp_flags)
