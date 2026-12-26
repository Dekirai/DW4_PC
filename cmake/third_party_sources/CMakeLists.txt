# Only the third-party sources of ../third_party.cmake: downloaded, checked
# against their SHA-256 and unpacked into <build folder>/_deps/<name>-src. The
# Android build reads them from there (android/app/build.gradle, dw4.depsDir),
# and scripts/github_build.ps1 hands the same folder to the Windows builds.
#   cmake -S cmake/third_party_sources -B build/github/sources -G Ninja
cmake_minimum_required(VERSION 3.24)
project(dw4_third_party_sources LANGUAGES NONE)
if(POLICY CMP0169)
  cmake_policy(SET CMP0169 OLD) # (fetch without configuring: nothing is built here)
endif()
include(${CMAKE_CURRENT_LIST_DIR}/../third_party.cmake)
foreach(name SDL3 imgui_src pl_mpeg_src stb_src zstd_src)
  FetchContent_Populate(${name})
endforeach()
